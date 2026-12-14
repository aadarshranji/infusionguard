/* ig_os.h - InfusionGuard's thin OS interface.
 *
 * The daemons in src/qnx/ are written against this header. Two implementations:
 *   src/qnx/ig_os_qnx.c     real QNX Neutrino message passing: name_attach,
 *                           MsgReceive/MsgReply, MsgSendPulse, timer pulses
 *   src/posix/ig_os_posix.c Linux development stand-in using Unix-domain
 *                           SOCK_SEQPACKET sockets with the same blocking
 *                           send/receive/reply semantics
 *
 * Model (identical to QNX):
 *   - A server owns a channel. ig_chan_receive() blocks until a pulse or a
 *     message arrives.
 *   - A client sends a message with ig_conn_send(): it BLOCKS until the server
 *     calls ig_chan_reply() (send-receive-reply).
 *   - A pulse (code + 32-bit value) is fire-and-forget, never blocks the sender.
 *   - A periodic timer delivers pulses into the owner's own channel.
 */
#ifndef IG_OS_H
#define IG_OS_H
#include <stddef.h>
#include <stdint.h>

#define IG_MSG_MAX 1024     /* largest message any InfusionGuard process sends */

typedef struct ig_chan ig_chan_t;

enum { IG_RX_PULSE = 1, IG_RX_MSG = 2 };

typedef struct {
    int    kind;    /* IG_RX_PULSE or IG_RX_MSG                 */
    int    code;    /* pulse code                               */
    int    value;   /* pulse value                              */
    long   rcvid;   /* pass to ig_chan_reply() for messages     */
    size_t len;     /* message bytes received                   */
} ig_rx_t;

/* Server side. name == NULL creates a private channel (timer pulses only). */
ig_chan_t *ig_chan_create(const char *name);
/* Periodic pulse into this channel: every period_us, pulse (code, 0) at priority prio. */
int  ig_chan_timer(ig_chan_t *c, unsigned period_us, int code, int prio);
/* Blocks. Returns 0 and fills rx/buf, or -1 on error. */
int  ig_chan_receive(ig_chan_t *c, void *buf, size_t cap, ig_rx_t *rx);
/* status >= 0: normal reply, the sender's ig_conn_send returns status.
 * status < 0: error reply, the sender gets -1 with errno = -status. */
int  ig_chan_reply(ig_chan_t *c, long rcvid, int status, const void *data, size_t len);
void ig_chan_destroy(ig_chan_t *c);

/* Client side. Returns a connection id >= 0, or -1. */
int  ig_conn_open(const char *name);
int  ig_conn_send(int conn, const void *smsg, size_t slen, void *rmsg, size_t rlen);
int  ig_conn_pulse(int conn, int prio, int code, int value);
void ig_conn_close(int conn);

/* Common helpers (src/platform/ig_common.c, portable POSIX). */
uint64_t    ig_now_ns(void);                  /* CLOCK_MONOTONIC, system wide */
int         ig_set_priority(int prio);        /* SCHED_FIFO at prio; 0 ok, -1 not permitted */
int         ig_get_priority(void);
const char *ig_run_dir(void);                 /* $IG_RUN_DIR or /tmp/infusionguard */
int         ig_write_pidfile(const char *prog);
int         ig_read_pidfile(const char *prog);
void        ig_sleep_ms(unsigned ms);

#endif
