/* safetyd.c - the independent safety supervisor.
 *
 * Design points (the reason this project exists):
 *   - Separate process, higher priority (60) than the controller (40).
 *   - Its own named channel. Three kinds of traffic arrive on it:
 *       pulse IG_PULSE_TICK       every 20 ms from its own timer
 *       pulse IG_PULSE_HEARTBEAT  from flowctl every 50 ms
 *       messages                  REARM / QUERY from faultctl and ui_tcp
 *   - Reads the pump state ITSELF through its own /dev/pump0 file descriptor,
 *     never through the controller.
 *   - On any rule violation: EMERGENCY_STOP first, then alarm, then audit.
 *   - Measures reaction time: fault injection timestamp -> motor stopped.
 *   - Stays in the safe state until an operator REARM; safetyd itself then
 *     resets the pump, so nothing else can release the e-stop.
 *
 * QNX features: name_attach channel, timer pulses, MsgReceive of pulses and
 * messages in one loop, MsgReply, devctl, SCHED_FIFO priority (ig_os_qnx.c).
 *
 * Usage: safetyd [-r rate_mL_per_h] [-v vtbi_mL]
 */
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/ig_client.h"
#include "../platform/pump_dev.h"
#include "../core/safety_rules.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TICK_US 20000

static const int reason_to_alarm[SR_COUNT] = {
    [SR_OK] = -1, [SR_AIR] = AL_AIR, [SR_OCCLUSION] = AL_OCCLUSION,
    [SR_OVER_INFUSION] = AL_OVER_INFUSION, [SR_IMPLAUSIBLE] = AL_IMPLAUSIBLE,
    [SR_HEARTBEAT_LOST] = AL_HEARTBEAT_LOST,
};

int main(int argc, char **argv)
{
    double rx = 120.0, vtbi = 50.0;
    int opt;
    while ((opt = getopt(argc, argv, "r:v:")) != -1) {
        if (opt == 'r') rx = atof(optarg);
        else if (opt == 'v') vtbi = atof(optarg);
        else { fprintf(stderr, "usage: safetyd [-r mL/h] [-v mL]\n"); return 2; }
    }
    ig_log_init("safetyd");
    ig_write_pidfile("safetyd");
    if (ig_set_priority(IG_PRIO_SAFETYD) != 0)
        ig_log(IG_LOG_INFO, "priority %d not granted (needs root)", IG_PRIO_SAFETYD);

    ig_chan_t *ch = ig_chan_create(IG_NAME_SAFETYD);
    if (!ch) { ig_log(IG_LOG_ERROR, "cannot create channel: %s", strerror(errno)); return 1; }

    pumpdev_t *pd = NULL;
    for (int i = 0; i < 50 && !(pd = pumpdev_open()); i++) ig_sleep_ms(100);
    if (!pd) { ig_log(IG_LOG_ERROR, "cannot open pump device"); return 1; }

    if (ig_chan_timer(ch, TICK_US, IG_PULSE_TICK, IG_PRIO_SAFETYD) != 0) {
        ig_log(IG_LOG_ERROR, "cannot start tick timer: %s", strerror(errno));
        return 1;
    }

    safety_cfg_t cfg;
    safety_state_t st;
    safety_default_cfg(&cfg, rx, vtbi);
    safety_init(&st, ig_now_ns());

    ig_safety_reply_t stat;
    memset(&stat, 0, sizeof stat);
    stat.armed = 1;
    uint64_t last_tick_ns = 0;

    ig_log(IG_LOG_INFO, "armed: tick %d ms, heartbeat timeout %llu ms, pressure limit %.0f mmHg",
           TICK_US / 1000, (unsigned long long)(cfg.hb_timeout_ns / 1000000ull), cfg.p_limit_mmhg);
    ig_audit("safetyd", "ARMED", "rate_mlh=%.1f vtbi_ml=%.2f tick_ms=%d hb_timeout_ms=200 p_limit=%.0f",
             rx, vtbi, TICK_US / 1000, cfg.p_limit_mmhg);

    union { ig_hdr_t hdr; uint8_t raw[IG_MSG_MAX]; } msg;
    ig_rx_t r;
    for (;;) {
        if (ig_chan_receive(ch, &msg, sizeof msg, &r) != 0) continue;
        uint64_t now = ig_now_ns();

        if (r.kind == IG_RX_PULSE && r.code == IG_PULSE_HEARTBEAT) {
            safety_heartbeat(&st, (uint32_t)r.value, now);
            stat.hb_count = st.hb_count;
            continue;
        }

        if (r.kind == IG_RX_MSG) {
            if (msg.hdr.type == IG_MSG_SAFETY_QUERY) {
                ig_chan_reply(ch, r.rcvid, 0, &stat, sizeof stat);
            } else if (msg.hdr.type == IG_MSG_SAFETY_REARM) {
                /* Only the supervisor releases the e-stop. Doing the pump reset here,
                 * inside this single-threaded loop, means no supervision tick can
                 * run between "pump reset" and "rules re-armed". */
                int ok = pumpdev_reset(pd) == EOK;
                if (ok) {
                    safety_init(&st, now);
                    st.hb_count = 1;              /* fresh 200 ms window starts now */
                    st.last_hb_ns = now;
                    stat.tripped = 0;
                    stat.reason = SR_OK;
                    stat.detail[0] = '\0';
                    ig_log(IG_LOG_INFO, "re-armed by operator");
                    ig_chan_reply(ch, r.rcvid, 0, NULL, 0);
                    ig_audit("safetyd", "REARMED", "supervisor re-armed");
                } else {
                    ig_chan_reply(ch, r.rcvid, -EBUSY, NULL, 0);
                }
            } else {
                ig_chan_reply(ch, r.rcvid, -ENOSYS, NULL, 0);
            }
            continue;
        }

        if (r.kind != IG_RX_PULSE || r.code != IG_PULSE_TICK) continue;

        /* ---- 20 ms supervision tick ---- */
        stat.ticks++;
        if (last_tick_ns) {
            double late = (double)(now - last_tick_ns) / 1e6 - TICK_US / 1000.0;
            if (late > stat.max_tick_late_ms) stat.max_tick_late_ms = late;
        }
        last_tick_ns = now;

        pump_state_t s;
        if (pumpdev_get_state(pd, &s) != EOK) {
            ig_log(IG_LOG_ERROR, "cannot read pump state");
            continue;
        }
        if (stat.tripped) {
            /* Safe state: keep the motor off no matter what anyone else commands. */
            if (!s.estop || s.motor_rate_sps > 0.0) pumpdev_estop(pd, PUMP_SRC_SAFETYD, NULL);
            continue;
        }

        char detail[160];
        safety_reason_t why = safety_check(&st, &cfg, &s, now, detail, sizeof detail);
        if (why == SR_OK) continue;

        /* 1) stop the motor - nothing else comes first */
        pump_state_t after;
        int rc = pumpdev_estop(pd, PUMP_SRC_SAFETYD, &after);
        uint64_t stop_ns = (rc == EOK) ? after.estop_t_ns : ig_now_ns();

        stat.tripped = 1;
        stat.trips++;
        stat.reason = why;
        snprintf(stat.detail, sizeof stat.detail, "%s", detail);
        stat.last_trip_to_stop_ms = (double)(stop_ns - now) / 1e6;
        stat.last_fault_to_stop_ms = (s.fault_t_ns && s.fault_t_ns <= stop_ns)
                                     ? (double)(stop_ns - s.fault_t_ns) / 1e6 : -1.0;

        /* 2) alarm, 3) audit, 4) log */
        ig_alarm(IG_MSG_ALARM_RAISE, reason_to_alarm[why]);
        ig_audit("safetyd", "ESTOP",
                 "reason=%s fault_to_stop_ms=%.1f detect_to_stop_ms=%.3f motor_after=%.0f detail=%s",
                 safety_reason_name(why), stat.last_fault_to_stop_ms, stat.last_trip_to_stop_ms,
                 after.motor_rate_sps, detail);
        ig_log(IG_LOG_WARN, "EMERGENCY STOP: %s (%s) fault->stop %.1f ms",
               safety_reason_name(why), detail, stat.last_fault_to_stop_ms);
    }
}
