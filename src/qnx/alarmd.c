/* alarmd.c - alarm manager: priorities, latching, acknowledge.
 *
 * Receives RAISE / CLEAR / ACK / QUERY messages on its own named channel
 * (MsgReceive), applies src/core/alarm_fsm.c, logs every transition to slog2
 * and auditd, and publishes the current banner:
 *   - always to $IG_RUN_DIR/alarm (plain text file)
 *   - on QNX, also to the PPS object /pps/infusionguard/alarm if /pps exists
 *     (PPS: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.pps.developer/topic/about.html)
 */
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/ig_client.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static void publish(const alarm_table_t *t)
{
    int top = alarm_top(t);
    const char *name = top >= 0 ? alarm_name((alarm_id_t)top) : "NONE";
    const char *prio = top >= 0 ? alarm_prio_name(alarm_priority((alarm_id_t)top)) : "none";
    const char *state = top >= 0 ? alarm_state_name(t->state[top]) : "inactive";

    char path[300], tmp[310];
    snprintf(path, sizeof path, "%s/alarm", ig_run_dir());
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (f) {
        fprintf(f, "banner=%s priority=%s state=%s sounding=%d\n", name, prio, state, alarm_sounding(t));
        fclose(f);
        rename(tmp, path);
    }
#ifdef __QNX__
    /* PPS objects are plain files with attr::value lines; writers update, readers can wait. */
    struct stat sb;
    if (stat("/pps", &sb) == 0) {
        mkdir("/pps/infusionguard", 0777);
        FILE *p = fopen("/pps/infusionguard/alarm", "w");
        if (p) {
            fprintf(p, "banner::%s\npriority::%s\nstate::%s\nsounding::%d\n", name, prio, state, alarm_sounding(t));
            fclose(p);
        }
    }
#endif
}

static void note(alarm_id_t id, alarm_change_t c, const char *why)
{
    if (!c.changed) return;
    ig_log(c.to == AS_ACTIVE ? IG_LOG_WARN : IG_LOG_INFO, "%s (%s): %s -> %s [%s]",
           alarm_name(id), alarm_prio_name(alarm_priority(id)),
           alarm_state_name(c.from), alarm_state_name(c.to), why);
    ig_audit("alarmd", "ALARM", "alarm=%s priority=%s %s->%s by=%s", alarm_name(id),
             alarm_prio_name(alarm_priority(id)), alarm_state_name(c.from), alarm_state_name(c.to), why);
}

int main(void)
{
    ig_log_init("alarmd");
    ig_write_pidfile("alarmd");
    if (ig_set_priority(IG_PRIO_ALARMD) != 0)
        ig_log(IG_LOG_INFO, "priority %d not granted (needs root)", IG_PRIO_ALARMD);

    ig_chan_t *ch = ig_chan_create(IG_NAME_ALARMD);
    if (!ch) { ig_log(IG_LOG_ERROR, "cannot create channel: %s", strerror(errno)); return 1; }

    alarm_table_t t;
    alarm_init(&t);
    publish(&t);
    ig_log(IG_LOG_INFO, "alarm manager ready");

    union { ig_hdr_t hdr; ig_alarm_msg_t a; uint8_t raw[IG_MSG_MAX]; } m;
    ig_rx_t r;
    for (;;) {
        if (ig_chan_receive(ch, &m, sizeof m, &r) != 0 || r.kind != IG_RX_MSG) continue;
        uint64_t now = ig_now_ns();
        switch (m.hdr.type) {
        case IG_MSG_ALARM_QUERY: {
            ig_alarm_reply_t rep;
            rep.table = t;
            rep.top = alarm_top(&t);
            rep.sounding = alarm_sounding(&t);
            ig_chan_reply(ch, r.rcvid, 0, &rep, sizeof rep);
            continue;
        }
        case IG_MSG_ALARM_RAISE:
        case IG_MSG_ALARM_CLEAR:
        case IG_MSG_ALARM_ACK: {
            int type = m.hdr.type, id = m.a.id;
            /* Reply first: senders such as safetyd must not wait on our logging. */
            ig_chan_reply(ch, r.rcvid, 0, NULL, 0);
            if (type == IG_MSG_ALARM_ACK && id < 0) {
                for (int i = 0; i < AL_COUNT; i++) note((alarm_id_t)i, alarm_ack(&t, (alarm_id_t)i, now), "operator");
            } else if (type == IG_MSG_ALARM_RAISE) {
                note((alarm_id_t)id, alarm_raise(&t, (alarm_id_t)id, now), "raise");
            } else if (type == IG_MSG_ALARM_CLEAR) {
                note((alarm_id_t)id, alarm_clear(&t, (alarm_id_t)id, now), "condition cleared");
            } else {
                note((alarm_id_t)id, alarm_ack(&t, (alarm_id_t)id, now), "operator");
            }
            publish(&t);
            continue;
        }
        default:
            ig_chan_reply(ch, r.rcvid, -ENOSYS, NULL, 0);
        }
    }
}
