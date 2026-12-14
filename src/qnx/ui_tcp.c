/* ui_tcp.c - streams live state to the host dashboard as newline-delimited JSON.
 *
 * The QNX QEMU image uses a bridged network, so the VM connects OUT to the
 * host PC's bridge address (usually 192.168.122.1) where host/dash_server.py
 * listens on 0.0.0.0:7070. Every 200 ms it sends:
 *   {"t_ms":..,"pump":{..},"safety":{..},"alarm":{..},"audit":[new lines]}
 * The dashboard can send back one command per line, e.g. {"cmd":"occlusion"},
 * which runs the same operator action as faultctl.
 *
 * Plain BSD sockets (QNX io-sock): link with -lsocket on QNX.
 *   socket/connect: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/connect.html
 *
 * Usage: ui_tcp [-h host_ip] [-p port] [-c]   (-c also prints a console line)
 */
#define _POSIX_C_SOURCE 200809L
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/ig_client.h"
#include "../platform/pump_dev.h"
#include "../core/safety_rules.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int connect_host(const char *host, int port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    return fd;
}

/* Escape a string for JSON (audit lines are already JSON, we embed them raw). */
static int append(char *out, size_t cap, size_t *len, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
#include <stdarg.h>
static int append(char *out, size_t cap, size_t *len, const char *fmt, ...)
{
    if (*len >= cap) return -1;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + *len, cap - *len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *len) { *len = cap; return -1; }
    *len += (size_t)n;
    return 0;
}

/* Read audit lines appended since last call (at most max_lines). */
static void audit_tail(long *offset, char *out, size_t cap, size_t *len, int max_lines)
{
    char path[400];
    snprintf(path, sizeof path, "%s/audit.jsonl", ig_run_dir());
    FILE *f = fopen(path, "r");
    append(out, cap, len, "\"audit\":[");
    if (f) {
        fseek(f, 0, SEEK_END);
        long end = ftell(f);
        if (*offset > end) *offset = 0;           /* file was replaced */
        fseek(f, *offset, SEEK_SET);
        char line[700];
        int n = 0;
        while (n < max_lines && fgets(line, sizeof line, f)) {
            size_t l = strlen(line);
            if (l == 0 || line[l - 1] != '\n') break;    /* partial line: wait */
            line[l - 1] = '\0';
            append(out, cap, len, "%s%s", n ? "," : "", line);
            *offset = ftell(f);
            n++;
        }
        fclose(f);
    }
    append(out, cap, len, "]");
}

int main(int argc, char **argv)
{
    const char *host = "127.0.0.1";
    int port = 7070, console = 0, opt;
    while ((opt = getopt(argc, argv, "h:p:c")) != -1) {
        if (opt == 'h') host = optarg;
        else if (opt == 'p') port = atoi(optarg);
        else if (opt == 'c') console = 1;
        else { fprintf(stderr, "usage: ui_tcp [-h host_ip] [-p port] [-c]\n"); return 2; }
    }
    signal(SIGPIPE, SIG_IGN);
    ig_log_init("ui_tcp");
    ig_write_pidfile("ui_tcp");
    ig_set_priority(IG_PRIO_UI);
    ig_log(IG_LOG_INFO, "streaming to %s:%d", host, port);

    int fd = -1;
    long audit_off = 0;
    uint64_t next_try = 0;
    char inbuf[512];
    size_t inlen = 0;
    static char out[24000];

    for (;;) {
        uint64_t now = ig_now_ns();
        if (fd < 0 && now >= next_try) {
            fd = connect_host(host, port);
            if (fd >= 0) { ig_log(IG_LOG_INFO, "connected to dashboard"); audit_off = 0; }
            else next_try = now + 2000000000ull;
        }

        pump_state_t s;
        memset(&s, 0, sizeof s);
        pumpdev_t *pd = pumpdev_open();
        int have_pump = pd && pumpdev_get_state(pd, &s) == 0;
        if (pd) pumpdev_close(pd);
        ig_safety_reply_t sf; memset(&sf, 0, sizeof sf);
        ig_alarm_reply_t al;  memset(&al, 0, sizeof al); al.top = -1;
        int have_sf = ig_safety_query(&sf) == 0;
        int have_al = ig_alarm_query(&al) == 0;

        size_t len = 0;
        append(out, sizeof out, &len, "{\"t_ms\":%llu,", (unsigned long long)(now / 1000000ull));
        append(out, sizeof out, &len,
               "\"pump\":{\"ok\":%d,\"flow_meas\":%.2f,\"flow_true\":%.2f,\"pressure\":%.1f,\"volume\":%.4f,"
               "\"syringe\":%.3f,\"motor\":%.1f,\"air\":%u,\"estop\":%u,\"faults\":%u},",
               have_pump, s.flow_meas_mlh, s.flow_true_mlh, s.pressure_mmhg, s.volume_ml,
               s.syringe_ml, s.motor_rate_sps, s.air, s.estop, s.faults);
        append(out, sizeof out, &len,
               "\"safety\":{\"ok\":%d,\"tripped\":%d,\"reason\":\"%s\",\"trips\":%u,\"fault_to_stop_ms\":%.1f,"
               "\"hb\":%u,\"max_tick_late_ms\":%.2f},",
               have_sf, sf.tripped, safety_reason_name((safety_reason_t)sf.reason), sf.trips,
               sf.last_fault_to_stop_ms, sf.hb_count, sf.max_tick_late_ms);
        append(out, sizeof out, &len, "\"alarm\":{\"ok\":%d,\"top\":\"%s\",\"priority\":\"%s\",\"state\":\"%s\",\"sounding\":%d},",
               have_al, al.top >= 0 ? alarm_name((alarm_id_t)al.top) : "NONE",
               al.top >= 0 ? alarm_prio_name(alarm_priority((alarm_id_t)al.top)) : "none",
               al.top >= 0 ? alarm_state_name(al.table.state[al.top]) : "inactive", al.sounding);
        if (fd >= 0) audit_tail(&audit_off, out, sizeof out - 4, &len, 20);
        else append(out, sizeof out, &len, "\"audit\":[]");
        append(out, sizeof out, &len, "}\n");

        if (console) {
            printf("\rflow %6.1f mL/h  P %5.0f mmHg  vol %7.3f mL  %s  alarm %-18s",
                   s.flow_meas_mlh, s.pressure_mmhg, s.volume_ml, s.estop ? "ESTOP" : "run  ",
                   al.top >= 0 ? alarm_name((alarm_id_t)al.top) : "none");
            fflush(stdout);
        }

        if (fd >= 0 && len < sizeof out) {
            if (send(fd, out, len, 0) < 0) { close(fd); fd = -1; ig_log(IG_LOG_WARN, "dashboard disconnected"); }
        }

        /* Wait up to 200 ms for commands from the dashboard. */
        if (fd >= 0) {
            struct pollfd pf = { fd, POLLIN, 0 };
            if (poll(&pf, 1, 200) > 0) {
                ssize_t got = recv(fd, inbuf + inlen, sizeof inbuf - 1 - inlen, 0);
                if (got <= 0) { close(fd); fd = -1; continue; }
                inlen += (size_t)got;
                inbuf[inlen] = '\0';
                char *nl;
                while ((nl = strchr(inbuf, '\n')) != NULL) {
                    *nl = '\0';
                    /* tolerant parse of {"cmd": "name"} (optional spaces) */
                    char *c = strstr(inbuf, "\"cmd\"");
                    if (c) c = strchr(c + 5, ':');
                    if (c) c = strchr(c, '"');
                    if (c) {
                        c += 1;
                        char *e = strchr(c, '"');
                        if (e) {
                            *e = '\0';
                            char msg[160];
                            ig_action("dashboard", c, msg, sizeof msg);
                            ig_log(IG_LOG_INFO, "dashboard command '%s': %s", c, msg);
                        }
                    }
                    size_t used = (size_t)(nl - inbuf) + 1;
                    memmove(inbuf, nl + 1, inlen - used + 1);
                    inlen -= used;
                }
                if (inlen >= sizeof inbuf - 1) inlen = 0;
            }
        } else {
            ig_sleep_ms(200);
        }
    }
}
