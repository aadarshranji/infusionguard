/* pumpsim_resmgr.c - the simulated pump mechanism as a QNX resource manager at /dev/pump0.
 *
 * Any process can now use the pump like a file:
 *   cat /dev/pump0                      -> one-line text status (io_read below)
 *   devctl(fd, DCMD_PUMP_GET_STATE ...) -> binary snapshot      (io_devctl below)
 * The physics lives in src/core/pump_model.c and is advanced on every request.
 *
 * QNX calls used, with documentation:
 *   dispatch_create, resmgr_attach, iofunc_func_init, iofunc_attr_init
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_attach.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/d/dispatch_create.html
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/i/iofunc_func_init.html
 *   dispatch_context_alloc / dispatch_block / dispatch_handler (the server loop)
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/d/dispatch_block.html
 *   io_read handler, iofunc_read_verify, _IO_SET_READ_NBYTES
 *     https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.resmgr/topic/read_write_Sample_IO_READ.html
 *   io_devctl handler, iofunc_devctl_default, _IO_INPUT_PAYLOAD/_IO_OUTPUT_PAYLOAD, _RESMGR_PTR
 *     https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.getting_started/topic/s1_resmgr_io_devctl.html
 *     https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.resmgr/topic/messages_Sample_IO_DEVCTL.html
 * If the compiler rejects _IO_INPUT_PAYLOAD, use the older _DEVCTL_DATA(msg->i) (see docs/RUN_ON_QNX.md).
 */
#ifdef __QNX__
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <devctl.h>
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/pump_dev.h"

static pump_model_t g_model;
static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t io_funcs;
static iofunc_attr_t attr;

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb)
{
    static char text[320];
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    pump_state_t s;
    pump_get(&g_model, ig_now_ns(), &s);
    int len = pump_format_text(&s, text, sizeof text);

    size_t nbytes = 0;
    if (ocb->offset < len) {
        nbytes = (size_t)(len - ocb->offset);
        if (nbytes > msg->i.nbytes) nbytes = msg->i.nbytes;
    }
    _IO_SET_READ_NBYTES(ctp, nbytes);
    if (nbytes) {
        SETIOV(ctp->iov, text + ocb->offset, nbytes);
        ocb->offset += nbytes;
        return _RESMGR_NPARTS(1);
    }
    return _RESMGR_NPARTS(0);    /* EOF: cat stops here */
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb)
{
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) return status;

    /* Input and output share one buffer: pumpdev_handle copies input out first. */
    uint8_t local[sizeof(pump_estop_io_t) + sizeof(pump_state_t)];
    unsigned in_len = msg->i.nbytes;
    if (in_len > sizeof local) in_len = sizeof local;
    memcpy(local, _IO_INPUT_PAYLOAD(msg), in_len);

    uint32_t estop_before = g_model.s.estop;
    unsigned out_len = 0;
    int r = pumpdev_handle(&g_model, ig_now_ns(), (unsigned)msg->i.dcmd, local, in_len, &out_len);
    if (r != EOK) return r;
    if (!estop_before && g_model.s.estop)
        ig_log(IG_LOG_WARN, "EMERGENCY STOP latched (src=%u)", g_model.s.estop_src);

    if (out_len) memcpy(_IO_OUTPUT_PAYLOAD(msg), local, out_len);
    memset(&msg->o, 0, sizeof msg->o);
    msg->o.ret_val = EOK;
    msg->o.nbytes = out_len;
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o + out_len);
}

int main(void)
{
    ig_log_init("pumpsim");
    ig_write_pidfile("pumpsim");
    if (ig_set_priority(IG_PRIO_PUMPSIM) != 0)
        ig_log(IG_LOG_WARN, "could not set priority %d (run as root?)", IG_PRIO_PUMPSIM);

    pump_params_t p;
    pump_default_params(&p);
    pump_init(&g_model, &p, ig_now_ns());

    dispatch_t *dpp = dispatch_create();
    if (!dpp) { ig_log(IG_LOG_ERROR, "dispatch_create failed: %s", strerror(errno)); return 1; }

    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof rattr);
    rattr.nparts_max = 1;
    rattr.msg_max_size = 2048;

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.read = io_read;
    io_funcs.devctl = io_devctl;
    iofunc_attr_init(&attr, S_IFCHR | 0666, NULL, NULL);

    if (resmgr_attach(dpp, &rattr, IG_PUMP_PATH, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, &attr) == -1) {
        ig_log(IG_LOG_ERROR, "resmgr_attach(%s) failed: %s (are you root?)", IG_PUMP_PATH, strerror(errno));
        return 1;
    }
    ig_log(IG_LOG_INFO, "resource manager ready at %s", IG_PUMP_PATH);

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        dispatch_context_t *got = dispatch_block(ctp);
        if (!got) { ig_log(IG_LOG_ERROR, "dispatch_block: %s", strerror(errno)); continue; }
        ctp = got;
        dispatch_handler(ctp);
    }
}
#endif /* __QNX__ */
