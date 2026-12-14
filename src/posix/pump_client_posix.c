/* pump_client_posix.c - Linux stand-in for open("/dev/pump0") + devctl().
 * Sends each devctl as a message to the pumpsim stand-in's socket. */
#include "../platform/pump_dev.h"
#include "../platform/ig_os.h"
#include "../platform/ig_proto.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

struct pumpdev { int conn; };

typedef struct { ig_hdr_t hdr; uint32_t dcmd; uint32_t len; uint8_t data[512]; } pumpdev_msg_t;

pumpdev_t *pumpdev_open(void)
{
    int c = ig_conn_open(IG_NAME_PUMP);
    if (c < 0) return NULL;
    pumpdev_t *d = malloc(sizeof *d);
    if (!d) { ig_conn_close(c); return NULL; }
    d->conn = c;
    return d;
}

void pumpdev_close(pumpdev_t *d) { if (d) { ig_conn_close(d->conn); free(d); } }

/* Behaves like devctl(): returns EOK or an errno value. */
static int xdevctl(pumpdev_t *d, unsigned dcmd, void *data, unsigned len)
{
    pumpdev_msg_t m, r;
    memset(&m.hdr, 0, sizeof m.hdr);
    m.hdr.type = IG_MSG_PUMP_DEVCTL;
    m.dcmd = dcmd;
    m.len = len;
    if (len > sizeof m.data) return EINVAL;
    if (len) memcpy(m.data, data, len);
    int st = ig_conn_send(d->conn, &m, sizeof m, &r, sizeof r);
    if (st < 0) return errno ? errno : EIO;
    if (st != EOK) return st;
    if (r.len && data) memcpy(data, r.data, r.len < len ? r.len : len);
    return EOK;
}

int pumpdev_get_state(pumpdev_t *d, pump_state_t *out)
{ return xdevctl(d, DCMD_PUMP_GET_STATE, out, sizeof *out); }

int pumpdev_set_rate(pumpdev_t *d, double sps, uint32_t src)
{ pump_rate_cmd_t c = { sps, src, 0 }; return xdevctl(d, DCMD_PUMP_SET_RATE, &c, sizeof c); }

int pumpdev_inject(pumpdev_t *d, uint32_t bits)
{ pump_fault_cmd_t c = { bits, 0 }; return xdevctl(d, DCMD_PUMP_INJECT_FAULT, &c, sizeof c); }

int pumpdev_estop(pumpdev_t *d, uint32_t src, pump_state_t *after)
{
    pump_estop_io_t io;
    memset(&io, 0, sizeof io);
    io.src = src;
    int r = xdevctl(d, DCMD_PUMP_EMERGENCY_STOP, &io, sizeof io);
    if (r == EOK && after) *after = io.st;
    return r;
}

int pumpdev_reset(pumpdev_t *d) { return xdevctl(d, DCMD_PUMP_RESET, NULL, 0); }

int pumpdev_read_text(char *buf, int cap)
{
    pumpdev_t *d = pumpdev_open();
    if (!d) return ENOENT;
    pump_state_t s;
    int r = pumpdev_get_state(d, &s);
    pumpdev_close(d);
    if (r == EOK) pump_format_text(&s, buf, cap);
    return r;
}
