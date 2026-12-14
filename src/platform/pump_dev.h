/* pump_dev.h - the /dev/pump0 device interface: devctl commands plus a small client API.
 *
 * On QNX, pumpsim is a resource manager at /dev/pump0, and clients use
 * open() + devctl() + read(). On Linux the same client API talks to a
 * socket stand-in. Callers never see the difference.
 */
#ifndef IG_PUMP_DEV_H
#define IG_PUMP_DEV_H
#include <stdint.h>
#include "../core/pump_model.h"

#ifdef __QNX__
#include <devctl.h>     /* __DIOT, __DIOF, __DIOTF, __DION, _DCMD_MISC */
#else
/* Linux stand-in: same shape as the QNX macros, values only need to be unique. */
#define _DCMD_MISC 0x05
#define __DION(class, cmd)        (((class) << 8) | (cmd))
#define __DIOF(class, cmd, data)  ((sizeof(data) << 16) | ((class) << 8) | (cmd) | 0x40000000u)
#define __DIOT(class, cmd, data)  ((sizeof(data) << 16) | ((class) << 8) | (cmd) | 0x80000000u)
#define __DIOTF(class, cmd, data) ((sizeof(data) << 16) | ((class) << 8) | (cmd) | 0xC0000000u)
#endif

#ifndef EOK
#define EOK 0   /* QNX defines EOK in <errno.h>; Linux does not */
#endif

#define IG_PUMP_PATH "/dev/pump0"

typedef struct { double steps_per_s; uint32_t src; uint32_t pad; } pump_rate_cmd_t;
typedef struct { uint32_t fault_bits; uint32_t pad; } pump_fault_cmd_t;
typedef struct { uint32_t src; uint32_t pad; pump_state_t st; } pump_estop_io_t;

#define DCMD_PUMP_SET_RATE        __DIOT (_DCMD_MISC, 0x51, pump_rate_cmd_t)
#define DCMD_PUMP_GET_STATE       __DIOF (_DCMD_MISC, 0x52, pump_state_t)
#define DCMD_PUMP_INJECT_FAULT    __DIOT (_DCMD_MISC, 0x53, pump_fault_cmd_t)
#define DCMD_PUMP_EMERGENCY_STOP  __DIOTF(_DCMD_MISC, 0x54, pump_estop_io_t)
#define DCMD_PUMP_RESET           __DION (_DCMD_MISC, 0x55)

/* Shared request handler used by both device front ends (pumpdev_core.c).
 * data is in/out: input payload on entry, output payload on return.
 * Returns EOK (0) or an errno value; *out_len gets the output size. */
int pumpdev_handle(pump_model_t *m, uint64_t now_ns, unsigned dcmd,
                   void *data, unsigned in_len, unsigned *out_len);

/* Client API (src/qnx/pump_client_qnx.c or src/posix/pump_client_posix.c).
 * All return 0 or an errno value. */
typedef struct pumpdev pumpdev_t;
pumpdev_t *pumpdev_open(void);
void pumpdev_close(pumpdev_t *d);
int  pumpdev_get_state(pumpdev_t *d, pump_state_t *out);
int  pumpdev_set_rate(pumpdev_t *d, double steps_per_s, uint32_t src);
int  pumpdev_inject(pumpdev_t *d, uint32_t fault_bits);
int  pumpdev_estop(pumpdev_t *d, uint32_t src, pump_state_t *after);
int  pumpdev_reset(pumpdev_t *d);
int  pumpdev_read_text(char *buf, int cap);   /* what `cat /dev/pump0` shows */

#endif
