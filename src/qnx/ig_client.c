/* ig_client.c - see ig_client.h. Uses only ig_os.h, so the same code runs on
 * QNX (MsgSend over name_open connections) and on the Linux stand-in. */
#define _POSIX_C_SOURCE 200809L
#include "../platform/ig_client.h"
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/pump_dev.h"
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

static int g_audit = -1, g_alarm = -1, g_safety = -1;

/* Connect lazily and retry once if the server restarted. */
static int send_to(int *conn, const char *name, const void *s, size_t sl, void *r, size_t rl)
{
    for (int attempt = 0; attempt < 2; attempt++) {
        if (*conn < 0) *conn = ig_conn_open(name);
        if (*conn < 0) return -1;
        int st = ig_conn_send(*conn, s, sl, r, rl);
        if (st >= 0) return st;
        ig_conn_close(*conn);
        *conn = -1;
    }
    return -1;
}

uint64_t ig_audit(const char *src, const char *type, const char *fmt, ...)
{
    ig_audit_msg_t m;
    ig_audit_reply_t r;
    memset(&m, 0, sizeof m);
    m.hdr.type = IG_MSG_AUDIT_EVENT;
    m.t_ns = ig_now_ns();
    snprintf(m.src, sizeof m.src, "%s", src);
    snprintf(m.etype, sizeof m.etype, "%s", type);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m.text, sizeof m.text, fmt, ap);
    va_end(ap);
    memset(&r, 0, sizeof r);
    if (send_to(&g_audit, IG_NAME_AUDITD, &m, sizeof m, &r, sizeof r) < 0) return 0;
    return r.seq;
}

int ig_alarm(int type, int id)
{
    ig_alarm_msg_t m;
    memset(&m, 0, sizeof m);
    m.hdr.type = (uint16_t)type;
    m.id = id;
    return send_to(&g_alarm, IG_NAME_ALARMD, &m, sizeof m, NULL, 0) < 0 ? -1 : 0;
}

int ig_alarm_query(ig_alarm_reply_t *out)
{
    ig_hdr_t h = { IG_MSG_ALARM_QUERY, 0, 0 };
    return send_to(&g_alarm, IG_NAME_ALARMD, &h, sizeof h, out, sizeof *out) < 0 ? -1 : 0;
}

int ig_safety_query(ig_safety_reply_t *out)
{
    ig_hdr_t h = { IG_MSG_SAFETY_QUERY, 0, 0 };
    return send_to(&g_safety, IG_NAME_SAFETYD, &h, sizeof h, out, sizeof *out) < 0 ? -1 : 0;
}

int ig_safety_rearm(void)
{
    ig_hdr_t h = { IG_MSG_SAFETY_REARM, 0, 0 };
    return send_to(&g_safety, IG_NAME_SAFETYD, &h, sizeof h, NULL, 0);
}

const char *ig_action_list(void)
{
    return "occlusion air stuck runaway slip hang resume reset ack";
}

static int signal_flowctl(int sig)
{
    int pid = ig_read_pidfile("flowctl");
    if (pid <= 0) return -1;
    return kill((pid_t)pid, sig);
}

int ig_action(const char *who, const char *a, char *msg, int cap)
{
    static const struct { const char *name; uint32_t bit; } faults[] = {
        { "occlusion", PUMP_FAULT_OCCLUSION }, { "air", PUMP_FAULT_AIR },
        { "stuck", PUMP_FAULT_STUCK }, { "runaway", PUMP_FAULT_RUNAWAY },
        { "slip", PUMP_FAULT_SLIP },
    };
    char dummy[8];
    if (!msg) { msg = dummy; cap = sizeof dummy; }
    msg[0] = '\0';

    pumpdev_t *pd = pumpdev_open();
    if (!pd) { snprintf(msg, (size_t)cap, "pump device not reachable"); return -1; }
    int rc = 0;

    for (size_t i = 0; i < sizeof faults / sizeof faults[0]; i++) {
        if (strcmp(a, faults[i].name) == 0) {
            rc = pumpdev_inject(pd, faults[i].bit);
            ig_audit(who, "FAULT_INJECTED", "fault=%s", a);
            snprintf(msg, (size_t)cap, "injected %s fault (rc=%d)", a, rc);
            pumpdev_close(pd);
            return rc;
        }
    }
    if (strcmp(a, "hang") == 0) {
        /* Timestamp first (for the reaction-time measurement), then freeze the controller. */
        pumpdev_inject(pd, PUMP_FAULT_HANG_MARK);
        rc = signal_flowctl(SIGSTOP);
        ig_audit(who, "FAULT_INJECTED", "fault=hang (SIGSTOP flowctl) rc=%d", rc);
        snprintf(msg, (size_t)cap, rc == 0 ? "flowctl frozen with SIGSTOP" : "could not signal flowctl");
    } else if (strcmp(a, "resume") == 0) {
        rc = signal_flowctl(SIGCONT);
        ig_audit(who, "OPERATOR", "resume flowctl (SIGCONT) rc=%d", rc);
        snprintf(msg, (size_t)cap, rc == 0 ? "flowctl resumed" : "could not signal flowctl");
    } else if (strcmp(a, "reset") == 0) {
        signal_flowctl(SIGCONT);            /* harmless if it was not stopped */
        int sr = ig_safety_rearm();         /* safetyd resets the pump itself */
        if (sr != 0) rc = pumpdev_reset(pd);  /* supervisor not running: reset directly */
        for (int id = 0; id < AL_COUNT; id++) ig_alarm(IG_MSG_ALARM_CLEAR, id);
        ig_audit(who, "OPERATOR", "reset: faults cleared, safety re-arm %s", sr == 0 ? "accepted" : "refused");
        snprintf(msg, (size_t)cap, "pump reset, safetyd re-arm %s; latched alarms need ack",
                 sr == 0 ? "accepted" : "refused");
        if (sr != 0) rc = -1;
    } else if (strcmp(a, "ack") == 0) {
        rc = ig_alarm(IG_MSG_ALARM_ACK, -1);
        snprintf(msg, (size_t)cap, rc == 0 ? "all alarms acknowledged" : "alarmd not reachable");
    } else {
        snprintf(msg, (size_t)cap, "unknown action '%s' (try: %s)", a, ig_action_list());
        rc = -1;
    }
    pumpdev_close(pd);
    return rc;
}
