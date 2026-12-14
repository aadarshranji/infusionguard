/* auditd.c - tamper-evident audit logger.
 *
 * Server mode:   auditd [-f file]
 *   Receives IG_MSG_AUDIT_EVENT messages (senders block in MsgSend until the
 *   line is written and flushed), appends hash-chained JSON lines
 *   (src/core/audit_chain.c), and every 10 events writes the chain head hash
 *   to slog2 as an external anchor. If the file already exists it is verified
 *   first; a broken file is moved aside and a new chain is started.
 * Verify mode:   auditd -V file
 *   Prints "AUDIT OK lines=N head=<hash>" and exits 0, or
 *   "AUDIT TAMPERED line=N reason=..." and exits 1.
 */
#define _POSIX_C_SOURCE 200809L
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../core/audit_chain.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int verify_file(const char *path, audit_chain_t *c, audit_verify_t *v)
{
    FILE *f = fopen(path, "r");
    audit_verify_begin(v, c);
    if (!f) return errno == ENOENT ? 1 : -1;     /* 1 = no file yet */
    char line[AUDIT_LINE_MAX + 4];
    int rc = 0;
    while (fgets(line, sizeof line, f)) {
        if (audit_verify_line(v, c, line) != 0) { rc = -1; break; }
    }
    fclose(f);
    return rc;
}

int main(int argc, char **argv)
{
    char path[400];
    snprintf(path, sizeof path, "%s/audit.jsonl", ig_run_dir());
    int verify_only = 0, opt;
    while ((opt = getopt(argc, argv, "f:V:")) != -1) {
        if (opt == 'f') snprintf(path, sizeof path, "%s", optarg);
        else if (opt == 'V') { snprintf(path, sizeof path, "%s", optarg); verify_only = 1; }
        else { fprintf(stderr, "usage: auditd [-f file] | auditd -V file\n"); return 2; }
    }

    audit_chain_t chain;
    audit_verify_t v;
    if (verify_only) {
        int rc = verify_file(path, &chain, &v);
        if (rc == 0) { printf("AUDIT OK lines=%llu head=%s\n", (unsigned long long)v.lines_ok, v.head); return 0; }
        if (rc == 1) { printf("AUDIT MISSING %s\n", path); return 2; }
        printf("AUDIT TAMPERED line=%llu reason=%s (first %llu lines are intact)\n",
               (unsigned long long)v.bad_line, v.reason[0] ? v.reason : "cannot read file",
               (unsigned long long)v.lines_ok);
        return 1;
    }

    ig_log_init("auditd");
    ig_write_pidfile("auditd");
    if (ig_set_priority(IG_PRIO_AUDITD) != 0)
        ig_log(IG_LOG_INFO, "priority %d not granted (needs root)", IG_PRIO_AUDITD);

    int rc = verify_file(path, &chain, &v);
    char note[200] = "";
    if (rc < 0) {
        char aside[420];
        snprintf(aside, sizeof aside, "%s.tampered", path);
        rename(path, aside);
        ig_log(IG_LOG_ERROR, "existing log failed verification at line %llu (%s), moved to %s",
               (unsigned long long)v.bad_line, v.reason, aside);
        snprintf(note, sizeof note, "previous log failed verify at line %llu, moved aside",
                 (unsigned long long)v.bad_line);
        audit_chain_init(&chain);
    } else if (rc == 0) {
        ig_log(IG_LOG_INFO, "resuming chain: %llu lines verified", (unsigned long long)v.lines_ok);
    }

    FILE *out = fopen(path, "a");
    if (!out) { ig_log(IG_LOG_ERROR, "cannot open %s: %s", path, strerror(errno)); return 1; }

    ig_chan_t *ch = ig_chan_create(IG_NAME_AUDITD);
    if (!ch) { ig_log(IG_LOG_ERROR, "cannot create channel: %s", strerror(errno)); return 1; }
    ig_log(IG_LOG_INFO, "audit log %s, next seq %llu", path, (unsigned long long)chain.next_seq);

    char line[AUDIT_LINE_MAX];
    int n = audit_chain_append(&chain, ig_now_ns() / 1000000ull, "auditd", "START",
                               note[0] ? note : "audit chain open", line, sizeof line);
    if (n > 0) { fputs(line, out); fflush(out); }

    union { ig_hdr_t hdr; ig_audit_msg_t ev; uint8_t raw[IG_MSG_MAX]; } m;
    ig_rx_t r;
    for (;;) {
        if (ig_chan_receive(ch, &m, sizeof m, &r) != 0 || r.kind != IG_RX_MSG) continue;
        if (m.hdr.type != IG_MSG_AUDIT_EVENT || r.len < sizeof m.ev) {
            ig_chan_reply(ch, r.rcvid, -ENOSYS, NULL, 0);
            continue;
        }
        m.ev.src[sizeof m.ev.src - 1] = '\0';
        m.ev.etype[sizeof m.ev.etype - 1] = '\0';
        m.ev.text[sizeof m.ev.text - 1] = '\0';
        ig_audit_reply_t rep;
        memset(&rep, 0, sizeof rep);
        rep.seq = chain.next_seq;
        n = audit_chain_append(&chain, m.ev.t_ns / 1000000ull, m.ev.src, m.ev.etype, m.ev.text, line, sizeof line);
        if (n > 0) {
            fputs(line, out);
            fflush(out);
        } else {
            rep.seq = 0;
        }
        memcpy(rep.head, chain.prev, 65);
        ig_chan_reply(ch, r.rcvid, 0, &rep, sizeof rep);

        ig_log(IG_LOG_INFO, "#%llu %s %s %s", (unsigned long long)rep.seq, m.ev.src, m.ev.etype, m.ev.text);
        if (rep.seq % 10 == 0)
            ig_log(IG_LOG_INFO, "anchor seq=%llu head=%s", (unsigned long long)rep.seq, chain.prev);
    }
}
