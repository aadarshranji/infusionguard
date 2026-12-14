/* pumpdev_core.c - device request handling shared by the QNX resource manager
 * (src/qnx/pumpsim_resmgr.c) and the Linux stand-in (src/posix/pumpsim_posix.c). */
#include "pump_dev.h"
#include <errno.h>
#include <string.h>

int pumpdev_handle(pump_model_t *m, uint64_t now, unsigned dcmd,
                   void *data, unsigned in_len, unsigned *out_len)
{
    *out_len = 0;
    switch (dcmd) {
    case DCMD_PUMP_SET_RATE: {
        pump_rate_cmd_t c;
        if (in_len < sizeof c) return EINVAL;
        memcpy(&c, data, sizeof c);          /* copy input before anything else */
        return pump_set_rate(m, c.steps_per_s, now) == 0 ? EOK : EBUSY;
    }
    case DCMD_PUMP_GET_STATE:
        pump_get(m, now, (pump_state_t *)data);
        *out_len = sizeof(pump_state_t);
        return EOK;
    case DCMD_PUMP_INJECT_FAULT: {
        pump_fault_cmd_t c;
        if (in_len < sizeof c) return EINVAL;
        memcpy(&c, data, sizeof c);
        pump_inject(m, c.fault_bits, now);
        return EOK;
    }
    case DCMD_PUMP_EMERGENCY_STOP: {
        pump_estop_io_t io;
        if (in_len < sizeof(uint32_t)) return EINVAL;
        memcpy(&io.src, data, sizeof io.src);
        pump_estop(m, io.src, now);
        pump_get(m, now, &io.st);
        io.pad = 0;
        memcpy(data, &io, sizeof io);
        *out_len = sizeof io;
        return EOK;
    }
    case DCMD_PUMP_RESET:
        pump_reset(m, now);
        return EOK;
    default:
        return ENOSYS;
    }
}
