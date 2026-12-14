/* pumpsim_posix.c - Linux stand-in for src/qnx/pumpsim_resmgr.c.
 *
 * On QNX the pump simulator is a resource manager at /dev/pump0. Linux has no
 * resource managers, so here the same request handler (pumpdev_handle) sits
 * behind an ig_os channel, and a text status file $IG_RUN_DIR/pump0 is
 * refreshed every 100 ms so `cat` works like on QNX.
 */
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/pump_dev.h"
#include <stdio.h>
#include <string.h>

typedef struct { ig_hdr_t hdr; uint32_t dcmd; uint32_t len; uint8_t data[512]; } pumpdev_msg_t;

int main(void)
{
    ig_log_init("pumpsim");
    ig_write_pidfile("pumpsim");
    if (ig_set_priority(IG_PRIO_PUMPSIM) != 0)
        ig_log(IG_LOG_INFO, "running without real-time priority (normal on Linux without root)");

    pump_params_t p;
    pump_model_t model;
    pump_default_params(&p);
    pump_init(&model, &p, ig_now_ns());

    ig_chan_t *ch = ig_chan_create(IG_NAME_PUMP);
    if (!ch) { ig_log(IG_LOG_ERROR, "cannot create channel"); return 1; }
    ig_chan_timer(ch, 100000, IG_PULSE_TICK, IG_PRIO_PUMPSIM);
    ig_log(IG_LOG_INFO, "pump simulator ready (Linux stand-in for /dev/pump0)");

    char status_path[300], tmp_path[310];
    snprintf(status_path, sizeof status_path, "%s/pump0", ig_run_dir());
    snprintf(tmp_path, sizeof tmp_path, "%s.tmp", status_path);

    pumpdev_msg_t m;
    ig_rx_t rx;
    for (;;) {
        if (ig_chan_receive(ch, &m, sizeof m, &rx) != 0) continue;
        if (rx.kind == IG_RX_PULSE) {
            pump_state_t s;
            char line[300];
            pump_get(&model, ig_now_ns(), &s);
            pump_format_text(&s, line, sizeof line);
            FILE *f = fopen(tmp_path, "w");
            if (f) { fputs(line, f); fclose(f); rename(tmp_path, status_path); }
            continue;
        }
        if (rx.len < sizeof(ig_hdr_t) || m.hdr.type != IG_MSG_PUMP_DEVCTL) {
            ig_chan_reply(ch, rx.rcvid, -38 /* -ENOSYS */, NULL, 0);
            continue;
        }
        unsigned out_len = 0;
        uint32_t estop_before = model.s.estop;
        int st = pumpdev_handle(&model, ig_now_ns(), m.dcmd, m.data, m.len, &out_len);
        if (!estop_before && model.s.estop)
            ig_log(IG_LOG_WARN, "EMERGENCY STOP latched (src=%u)", model.s.estop_src);
        m.len = out_len;
        ig_chan_reply(ch, rx.rcvid, st, &m, sizeof m);
    }
}
