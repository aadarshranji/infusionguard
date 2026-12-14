/* pump_client_qnx.c - talk to the /dev/pump0 resource manager with open() and devctl().
 *   open:   https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/o/open.html
 *   devctl: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/d/devctl.html
 * Note: devctl() returns EOK or an errno value directly (it does not return -1). */
#ifdef __QNX__
#include "../platform/pump_dev.h"
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct pumpdev { int fd; };

pumpdev_t *pumpdev_open(void)
{
    int fd = open(IG_PUMP_PATH, O_RDWR);
    if (fd == -1) return NULL;
    pumpdev_t *d = malloc(sizeof *d);
    if (!d) { close(fd); return NULL; }
    d->fd = fd;
    return d;
}

void pumpdev_close(pumpdev_t *d) { if (d) { close(d->fd); free(d); } }

int pumpdev_get_state(pumpdev_t *d, pump_state_t *out)
{ return devctl(d->fd, DCMD_PUMP_GET_STATE, out, sizeof *out, NULL); }

int pumpdev_set_rate(pumpdev_t *d, double sps, uint32_t src)
{
    pump_rate_cmd_t c = { sps, src, 0 };
    return devctl(d->fd, DCMD_PUMP_SET_RATE, &c, sizeof c, NULL);
}

int pumpdev_inject(pumpdev_t *d, uint32_t bits)
{
    pump_fault_cmd_t c = { bits, 0 };
    return devctl(d->fd, DCMD_PUMP_INJECT_FAULT, &c, sizeof c, NULL);
}

int pumpdev_estop(pumpdev_t *d, uint32_t src, pump_state_t *after)
{
    pump_estop_io_t io;
    memset(&io, 0, sizeof io);
    io.src = src;
    int r = devctl(d->fd, DCMD_PUMP_EMERGENCY_STOP, &io, sizeof io, NULL);
    if (r == EOK && after) *after = io.st;
    return r;
}

int pumpdev_reset(pumpdev_t *d) { return devctl(d->fd, DCMD_PUMP_RESET, NULL, 0, NULL); }

int pumpdev_read_text(char *buf, int cap)
{
    int fd = open(IG_PUMP_PATH, O_RDONLY);
    if (fd == -1) return errno;
    ssize_t n = read(fd, buf, (size_t)cap - 1);
    close(fd);
    if (n < 0) return errno;
    buf[n] = '\0';
    return EOK;
}
#endif
