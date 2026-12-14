/* ig_os_qnx.c - QNX Neutrino implementation of ig_os.h (native message passing).
 *
 * Compiled only for QNX (make qnx / make qnx-native). Never compiled or run on
 * QNX by the author's tooling; see docs/RUN_ON_QNX.md.
 *
 * QNX calls used here, with their documentation:
 *   name_attach / name_detach / name_open / name_close  (<sys/dispatch.h>)
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/n/name_attach.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/n/name_open.html
 *   ChannelCreate / ConnectAttach / ConnectDetach      (<sys/neutrino.h>)
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channelcreate.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/connectattach.html
 *   MsgReceive / MsgReply / MsgError / MsgSend / MsgSendPulse
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgreceive.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgreply.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgsend.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgsendpulse.html
 *   timer_create / timer_settime with SIGEV_PULSE_INIT (periodic pulse into our channel)
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/timer_create.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/sigev_pulse_init.html
 */
#ifdef __QNX__
#include "../platform/ig_os.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <sys/siginfo.h>   /* SIGEV_PULSE_INIT */
#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/netmgr.h>

struct ig_chan {
    name_attach_t *att;    /* NULL for private channels */
    int chid;
    int self_coid;         /* connection to our own channel, for timer pulses */
};

/* Receive buffer must hold either a pulse or our largest message. */
typedef union {
    struct _pulse pulse;
    uint16_t      type;
    uint8_t       bytes[IG_MSG_MAX];
} rxbuf_t;

ig_chan_t *ig_chan_create(const char *name)
{
    ig_chan_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->self_coid = -1;
    if (name) {
        /* name_attach creates a channel and registers /dev/name/local/<name>. */
        c->att = name_attach(NULL, name, 0);
        if (!c->att) { free(c); return NULL; }
        c->chid = c->att->chid;
    } else {
        /* A private channel nobody else can look up: only our own timer pulses arrive. */
        c->chid = ChannelCreate(0);
        if (c->chid == -1) { free(c); return NULL; }
    }
    return c;
}

int ig_chan_timer(ig_chan_t *c, unsigned period_us, int code, int prio)
{
    struct sigevent ev;
    struct itimerspec its;
    timer_t tid;

    if (c->self_coid == -1) {
        c->self_coid = ConnectAttach(ND_LOCAL_NODE, 0, c->chid, _NTO_SIDE_CHANNEL, 0);
        if (c->self_coid == -1) return -1;
    }
    /* The kernel delivers a pulse with this code at this priority on every expiry. */
    SIGEV_PULSE_INIT(&ev, c->self_coid, prio, code, 0);
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) return -1;
    its.it_value.tv_sec = period_us / 1000000u;
    its.it_value.tv_nsec = (long)(period_us % 1000000u) * 1000L;
    its.it_interval = its.it_value;
    return timer_settime(tid, 0, &its, NULL);
}

int ig_chan_receive(ig_chan_t *c, void *buf, size_t cap, ig_rx_t *rx)
{
    rxbuf_t m;
    struct _msg_info info;
    for (;;) {
        long rcvid = MsgReceive(c->chid, &m, sizeof m, &info);
        if (rcvid == -1) {
            if (errno == EINTR) continue;
            return -1;
        }
        memset(rx, 0, sizeof *rx);
        if (rcvid == 0) {                         /* a pulse */
            if (m.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(m.pulse.scoid);     /* a name_open() client went away */
                continue;
            }
            if (m.pulse.code < 0) continue;       /* other system pulses */
            rx->kind = IG_RX_PULSE;
            rx->code = m.pulse.code;
            rx->value = m.pulse.value.sival_int;
            return 0;
        }
        if (m.type == _IO_CONNECT) {              /* sent by name_open() */
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        if (m.type > _IO_BASE && m.type <= _IO_MAX) {  /* other system messages */
            MsgError(rcvid, ENOSYS);
            continue;
        }
        size_t len = (size_t)info.msglen;
        if (len > cap) len = cap;
        memcpy(buf, &m, len);
        rx->kind = IG_RX_MSG;
        rx->rcvid = rcvid;
        rx->len = len;
        return 0;
    }
}

int ig_chan_reply(ig_chan_t *c, long rcvid, int status, const void *data, size_t len)
{
    (void)c;
    if (status < 0) return MsgError(rcvid, -status);
    return MsgReply(rcvid, status, data, len);
}

void ig_chan_destroy(ig_chan_t *c)
{
    if (!c) return;
    if (c->self_coid != -1) ConnectDetach(c->self_coid);
    if (c->att) name_detach(c->att, 0);
    else ChannelDestroy(c->chid);
    free(c);
}

int ig_conn_open(const char *name)
{
    return name_open(name, 0);    /* returns a coid, or -1 */
}

int ig_conn_send(int conn, const void *smsg, size_t slen, void *rmsg, size_t rlen)
{
    /* Blocks (SEND then REPLY blocked in `pidin`) until the server replies.
     * The server inherits our priority while it works on this message. */
    return (int)MsgSend(conn, smsg, slen, rmsg, rlen);
}

int ig_conn_pulse(int conn, int prio, int code, int value)
{
    return MsgSendPulse(conn, prio, code, value);
}

void ig_conn_close(int conn)
{
    if (conn >= 0) name_close(conn);
}
#endif /* __QNX__ */
