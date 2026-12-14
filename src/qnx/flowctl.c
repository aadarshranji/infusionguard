/* flowctl.c - the flow controller (normal-path software).
 *
 * Every 50 ms a timer pulse wakes it up. It reads the pump through /dev/pump0,
 * runs a PID loop on the measured flow, writes the motor rate with devctl, and
 * sends a heartbeat pulse to safetyd. It knows nothing about safety: if it
 * hangs or misbehaves, safetyd (a separate, higher-priority process) acts.
 *
 * QNX features used (through ig_os.h, see ig_os_qnx.c for the doc links):
 *   private channel + timer_create(SIGEV_PULSE) for the 50 ms period,
 *   MsgSendPulse for the heartbeat, devctl() on /dev/pump0, SCHED_FIFO priority 40.
 *
 * Usage: flowctl [-r rate_mL_per_h] [-v vtbi_mL]
 */
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/ig_client.h"
#include "../platform/pump_dev.h"
#include "../core/pid.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PERIOD_US 50000

int main(int argc, char **argv)
{
    double rx = 120.0, vtbi = 50.0;
    int opt;
    while ((opt = getopt(argc, argv, "r:v:")) != -1) {
        if (opt == 'r') rx = atof(optarg);
        else if (opt == 'v') vtbi = atof(optarg);
        else { fprintf(stderr, "usage: flowctl [-r mL/h] [-v mL]\n"); return 2; }
    }
    ig_log_init("flowctl");
    ig_write_pidfile("flowctl");
    if (ig_set_priority(IG_PRIO_FLOWCTL) != 0)
        ig_log(IG_LOG_INFO, "priority %d not granted (needs root)", IG_PRIO_FLOWCTL);

    pumpdev_t *pd = NULL;
    for (int i = 0; i < 50 && !(pd = pumpdev_open()); i++) ig_sleep_ms(100);
    if (!pd) { ig_log(IG_LOG_ERROR, "cannot open pump device"); return 1; }

    ig_chan_t *ch = ig_chan_create(NULL);
    if (!ch || ig_chan_timer(ch, PERIOD_US, IG_PULSE_TICK, IG_PRIO_FLOWCTL) != 0) {
        ig_log(IG_LOG_ERROR, "cannot create timer channel: %s", strerror(errno));
        return 1;
    }

    pump_params_t pp;
    pump_default_params(&pp);
    pid_t_ig pid;
    double ff = pump_mlh_to_sps(&pp, rx);
    pid_init(&pid, 0.5, 2.0, 0.0, -0.5 * rx, 0.5 * rx);   /* trim in mL/h around feed-forward */

    int safety = -1;
    uint32_t hb_seq = 0;
    int was_estop = 0, done = 0;
    ig_log(IG_LOG_INFO, "running: rate %.1f mL/h, VTBI %.2f mL, period %d ms", rx, vtbi, PERIOD_US / 1000);
    ig_audit("flowctl", "START", "rate_mlh=%.1f vtbi_ml=%.2f period_ms=%d", rx, vtbi, PERIOD_US / 1000);

    char buf[64];
    ig_rx_t r;
    for (;;) {
        if (ig_chan_receive(ch, buf, sizeof buf, &r) != 0) continue;
        if (r.kind != IG_RX_PULSE || r.code != IG_PULSE_TICK) continue;

        /* Heartbeat first: "I am alive and running my loop". */
        if (safety < 0) safety = ig_conn_open(IG_NAME_SAFETYD);
        if (safety >= 0 && ig_conn_pulse(safety, IG_PRIO_FLOWCTL, IG_PULSE_HEARTBEAT, (int)++hb_seq) != 0) {
            ig_conn_close(safety);
            safety = -1;
        }

        pump_state_t s;
        if (pumpdev_get_state(pd, &s) != EOK) {
            pumpdev_close(pd);
            pd = pumpdev_open();
            if (!pd) { ig_log(IG_LOG_ERROR, "pump device lost"); ig_sleep_ms(200); }
            continue;
        }
        if (s.estop) {
            if (!was_estop) ig_log(IG_LOG_WARN, "pump is e-stopped, holding output at 0");
            was_estop = 1;
            pid_reset(&pid);
            continue;
        }
        if (was_estop) {
            ig_log(IG_LOG_INFO, "e-stop cleared, resuming");
            ig_audit("flowctl", "RESUME", "pump reset, control loop resumed");
            was_estop = 0;
        }
        if (s.volume_ml >= vtbi) {
            pumpdev_set_rate(pd, 0.0, PUMP_SRC_FLOWCTL);
            if (!done) {
                done = 1;
                ig_log(IG_LOG_INFO, "infusion complete: %.3f mL", s.volume_ml);
                ig_alarm(IG_MSG_ALARM_RAISE, AL_INFUSION_COMPLETE);
                ig_audit("flowctl", "INFUSION_COMPLETE", "volume_ml=%.3f", s.volume_ml);
            }
            continue;
        }
        double trim = pid_update(&pid, rx, s.flow_meas_mlh, PERIOD_US / 1e6);
        double cmd = ff + pump_mlh_to_sps(&pp, trim);
        if (cmd < 0.0) cmd = 0.0;
        pumpdev_set_rate(pd, cmd, PUMP_SRC_FLOWCTL);
    }
}
