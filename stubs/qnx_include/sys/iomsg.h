/* STUB for syntax checking only. Real header: QNX SDP 8.0 <sys/iomsg.h>. */
#ifndef STUB_SYS_IOMSG_H
#define STUB_SYS_IOMSG_H
#include <stdint.h>
#define _IO_BASE     0x100
#define _IO_CONNECT  0x100
#define _IO_READ     0x101
#define _IO_DEVCTL   0x105
#define _IO_MAX      0x1FF
#define _IO_XTYPE_NONE 0x00000000
#define _IO_XTYPE_MASK 0x000000FF
struct _io_read  { uint16_t type; uint16_t combine_len; uint32_t nbytes; uint32_t xtype; uint32_t zero; };
typedef union { struct _io_read i; } io_read_t;
struct _io_devctl { uint16_t type; uint16_t combine_len; int32_t dcmd; uint32_t nbytes; int32_t zero; };
struct _io_devctl_reply { uint32_t zero; int32_t ret_val; uint32_t nbytes; int32_t zero2; };
typedef union { struct _io_devctl i; struct _io_devctl_reply o; } io_devctl_t;
#define _IO_INPUT_PAYLOAD(msg)  ((void *)((&(msg)->i) + 1))
#define _IO_OUTPUT_PAYLOAD(msg) ((void *)((&(msg)->o) + 1))
#define _DEVCTL_DATA(msg)       ((void *)(&(msg) + 1))
#endif
