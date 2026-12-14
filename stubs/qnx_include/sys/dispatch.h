/* STUB for syntax checking only. Real header: QNX SDP 8.0 <sys/dispatch.h>
 * (which also pulls in <sys/resmgr.h>). */
#ifndef STUB_SYS_DISPATCH_H
#define STUB_SYS_DISPATCH_H
#include <stddef.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/neutrino.h>
#include <sys/iomsg.h>

#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T void
#endif
#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T void
#endif

typedef struct _dispatch dispatch_t;
typedef struct _resmgr_context {
    long rcvid;
    struct _msg_info info;
    void *msg;
    int  status;
    size_t offset;
    struct iovec iov[1];
} resmgr_context_t;
typedef union _dispatch_context { resmgr_context_t resmgr_context; } dispatch_context_t;

typedef struct _name_attach { dispatch_t *dpp; int chid; int mntid; int zero[2]; } name_attach_t;
name_attach_t *name_attach(dispatch_t *dpp, const char *path, unsigned flags);
int  name_detach(name_attach_t *attach, unsigned flags);
int  name_open(const char *name, int flags);
int  name_close(int fd);

typedef struct _resmgr_attr { unsigned flags; unsigned nparts_max; unsigned msg_max_size; int (*other_func)(resmgr_context_t *, void *); unsigned reserved[4]; } resmgr_attr_t;
typedef struct _resmgr_connect_funcs { unsigned nfuncs; int (*open)(resmgr_context_t *, void *, RESMGR_HANDLE_T *, void *); } resmgr_connect_funcs_t;
typedef struct _resmgr_io_funcs {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb);
    int (*devctl)(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb);
} resmgr_io_funcs_t;

enum _file_type { _FTYPE_ANY = 0 };
#define _RESMGR_CONNECT_NFUNCS 8
#define _RESMGR_IO_NFUNCS      32
#define _RESMGR_DEFAULT        (-1)
#define _RESMGR_NPARTS(n)      (-(n) - 2)
#define _RESMGR_PTR(ctp, p, n) ((void)(ctp), (void)(p), (void)(n), -2)
#define SETIOV(iov, addr, len) ((iov)->iov_base = (void *)(addr), (iov)->iov_len = (len))
#define _IO_SET_READ_NBYTES(ctp, n) ((ctp)->status = (int)(n))

dispatch_t *dispatch_create(void);
dispatch_context_t *dispatch_context_alloc(dispatch_t *dpp);
dispatch_context_t *dispatch_block(dispatch_context_t *ctp);
int dispatch_handler(dispatch_context_t *ctp);
int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path, enum _file_type file_type,
                  unsigned flags, const resmgr_connect_funcs_t *connect_funcs,
                  const resmgr_io_funcs_t *io_funcs, RESMGR_HANDLE_T *handle);
#endif
