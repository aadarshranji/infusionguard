/* ig_os_posix.c - Linux development stand-in for QNX message passing.
 *
 * NOT used on QNX. Mapping:
 *   channel            -> listening AF_UNIX SOCK_SEQPACKET socket $IG_RUN_DIR/<name>.sock
 *   MsgSend/MsgReply   -> framed request on the socket, sender blocks reading the reply frame
 *   MsgSendPulse       -> framed one-way message, no reply
 *   timer pulse        -> helper thread with clock_nanosleep(TIMER_ABSTIME) writing into a pipe
 */
#define _GNU_SOURCE
#include "../platform/ig_os.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAGIC 0x49474631u   /* "IGF1" */
enum { F_PULSE = 1, F_MSG = 2, F_REPLY = 3 };
typedef struct { uint32_t magic; int32_t kind, code, value; uint32_t len; } frame_t;

#define MAX_CLIENTS 32

struct ig_chan {
    int lfd;                    /* listening socket, -1 for private channels */
    int pipe_rd, pipe_wr;       /* timer pulses */
    int clients[MAX_CLIENTS];
    int nclients;
    int rr;                     /* round-robin start for fairness */
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
};

typedef struct { int fd; unsigned period_us; int code; } timer_arg_t;

static void sock_path(const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s/%s.sock", ig_run_dir(), name);
}

ig_chan_t *ig_chan_create(const char *name)
{
    signal(SIGPIPE, SIG_IGN);
    ig_chan_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    int p[2];
    if (pipe(p) != 0) { free(c); return NULL; }
    c->pipe_rd = p[0];
    c->pipe_wr = p[1];
    fcntl(c->pipe_wr, F_SETFL, O_NONBLOCK);   /* a stopped process drops ticks, never blocks the timer */
    c->lfd = -1;
    if (name) {
        struct sockaddr_un a;
        memset(&a, 0, sizeof a);
        a.sun_family = AF_UNIX;
        sock_path(name, c->path, sizeof c->path);
        memcpy(a.sun_path, c->path, sizeof a.sun_path);
        c->lfd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        unlink(c->path);
        if (c->lfd < 0 || bind(c->lfd, (struct sockaddr *)&a, sizeof a) != 0 || listen(c->lfd, 16) != 0) {
            perror("ig_chan_create");
            ig_chan_destroy(c);
            return NULL;
        }
    }
    return c;
}

static void *timer_thread(void *arg)
{
    timer_arg_t *t = arg;
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    frame_t f = { MAGIC, F_PULSE, t->code, 0, 0 };
    for (;;) {
        next.tv_nsec += (long)t->period_us * 1000L;
        while (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR) {}
        if (write(t->fd, &f, sizeof f) < 0) { /* pipe full: tick dropped */ }
    }
    return NULL;
}

int ig_chan_timer(ig_chan_t *c, unsigned period_us, int code, int prio)
{
    (void)prio;
    timer_arg_t *t = malloc(sizeof *t);
    if (!t) return -1;
    t->fd = c->pipe_wr; t->period_us = period_us; t->code = code;
    pthread_t th;
    if (pthread_create(&th, NULL, timer_thread, t) != 0) { free(t); return -1; }
    pthread_detach(th);
    return 0;
}

static void drop_client(ig_chan_t *c, int idx)
{
    close(c->clients[idx]);
    c->clients[idx] = c->clients[--c->nclients];
}

int ig_chan_receive(ig_chan_t *c, void *buf, size_t cap, ig_rx_t *rx)
{
    uint8_t raw[sizeof(frame_t) + IG_MSG_MAX];
    for (;;) {
        struct pollfd pf[MAX_CLIENTS + 2];
        int n = 0;
        pf[n].fd = c->pipe_rd; pf[n].events = POLLIN; n++;
        int first_client = n;
        for (int i = 0; i < c->nclients; i++) { pf[n].fd = c->clients[i]; pf[n].events = POLLIN; n++; }
        int lidx = -1;
        if (c->lfd >= 0) { lidx = n; pf[n].fd = c->lfd; pf[n].events = POLLIN; n++; }

        if (poll(pf, (nfds_t)n, -1) < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        /* 1) timer pulses first */
        if (pf[0].revents & POLLIN) {
            frame_t f;
            if (read(c->pipe_rd, &f, sizeof f) == (ssize_t)sizeof f) {
                memset(rx, 0, sizeof *rx);
                rx->kind = IG_RX_PULSE; rx->code = f.code; rx->value = f.value;
                return 0;
            }
        }
        /* 2) client traffic, round robin */
        for (int k = 0; k < c->nclients; k++) {
            int i = (c->rr + k) % c->nclients;
            if (!(pf[first_client + i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            ssize_t got = recv(c->clients[i], raw, sizeof raw, 0);
            if (got <= 0) { drop_client(c, i); goto again; }
            frame_t f;
            if ((size_t)got < sizeof f) continue;
            memcpy(&f, raw, sizeof f);
            if (f.magic != MAGIC) continue;
            c->rr = i + 1;
            memset(rx, 0, sizeof *rx);
            if (f.kind == F_PULSE) {
                rx->kind = IG_RX_PULSE; rx->code = f.code; rx->value = f.value;
                return 0;
            }
            size_t len = (size_t)got - sizeof f;
            if (len > cap) len = cap;
            memcpy(buf, raw + sizeof f, len);
            rx->kind = IG_RX_MSG;
            rx->rcvid = c->clients[i];
            rx->len = len;
            return 0;
        }
        /* 3) new connections */
        if (lidx >= 0 && (pf[lidx].revents & POLLIN)) {
            int fd = accept4(c->lfd, NULL, NULL, SOCK_CLOEXEC);
            if (fd >= 0) {
                if (c->nclients < MAX_CLIENTS) c->clients[c->nclients++] = fd;
                else close(fd);
            }
        }
    again:;
    }
}

int ig_chan_reply(ig_chan_t *c, long rcvid, int status, const void *data, size_t len)
{
    (void)c;
    uint8_t raw[sizeof(frame_t) + IG_MSG_MAX];
    if (len > IG_MSG_MAX) len = IG_MSG_MAX;
    frame_t f = { MAGIC, F_REPLY, status, 0, (uint32_t)len };
    memcpy(raw, &f, sizeof f);
    if (len) memcpy(raw + sizeof f, data, len);
    return send((int)rcvid, raw, sizeof f + len, MSG_NOSIGNAL) < 0 ? -1 : 0;
}

void ig_chan_destroy(ig_chan_t *c)
{
    if (!c) return;
    for (int i = 0; i < c->nclients; i++) close(c->clients[i]);
    if (c->lfd >= 0) { close(c->lfd); unlink(c->path); }
    close(c->pipe_rd);
    close(c->pipe_wr);
    free(c);
}

int ig_conn_open(const char *name)
{
    signal(SIGPIPE, SIG_IGN);
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    sock_path(name, a.sun_path, sizeof a.sun_path);
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    return fd;
}

int ig_conn_send(int conn, const void *smsg, size_t slen, void *rmsg, size_t rlen)
{
    uint8_t raw[sizeof(frame_t) + IG_MSG_MAX];
    if (slen > IG_MSG_MAX) { errno = EMSGSIZE; return -1; }
    frame_t f = { MAGIC, F_MSG, 0, 0, (uint32_t)slen };
    memcpy(raw, &f, sizeof f);
    memcpy(raw + sizeof f, smsg, slen);
    if (send(conn, raw, sizeof f + slen, MSG_NOSIGNAL) < 0) return -1;
    for (;;) {                                  /* block until the reply, like MsgSend */
        ssize_t got = recv(conn, raw, sizeof raw, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) { errno = ESRCH; return -1; }
        if ((size_t)got < sizeof f) continue;
        memcpy(&f, raw, sizeof f);
        if (f.magic != MAGIC || f.kind != F_REPLY) continue;
        size_t len = (size_t)got - sizeof f;
        if (len > rlen) len = rlen;
        if (rmsg && len) memcpy(rmsg, raw + sizeof f, len);
        if (f.code < 0) { errno = -f.code; return -1; }
        return f.code;
    }
}

int ig_conn_pulse(int conn, int prio, int code, int value)
{
    (void)prio;
    frame_t f = { MAGIC, F_PULSE, code, value, 0 };
    return send(conn, &f, sizeof f, MSG_NOSIGNAL | MSG_DONTWAIT) < 0 ? -1 : 0;
}

void ig_conn_close(int conn) { if (conn >= 0) close(conn); }
