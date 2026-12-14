/* STUB for syntax checking only. Real header: QNX SDP 8.0 <sys/iofunc.h>. */
#ifndef STUB_SYS_IOFUNC_H
#define STUB_SYS_IOFUNC_H
#include <sys/types.h>
#include <sys/stat.h>
typedef struct _iofunc_attr { mode_t mode; off_t nbytes; } iofunc_attr_t;
typedef struct _iofunc_ocb { iofunc_attr_t *attr; int ioflag; off_t offset; } iofunc_ocb_t;
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T struct _iofunc_ocb
#endif
#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T struct _iofunc_attr
#endif
#include <sys/dispatch.h>
struct _client_info;
void iofunc_func_init(unsigned nconnect, resmgr_connect_funcs_t *connect,
                      unsigned nio, resmgr_io_funcs_t *io);
void iofunc_attr_init(iofunc_attr_t *attr, mode_t mode, iofunc_attr_t *dattr, struct _client_info *info);
int  iofunc_read_verify(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int  iofunc_devctl_default(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb);
#endif
