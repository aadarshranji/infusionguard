/* STUB for syntax checking only. Real header: QNX SDP 8.0 <devctl.h>. */
#ifndef STUB_DEVCTL_H
#define STUB_DEVCTL_H
#include <stddef.h>
#define _DCMD_MISC 0x05
#define __DION(class, cmd)        (((class) << 8) + (cmd))
#define __DIOF(class, cmd, data)  ((int)((sizeof(data) << 16) + ((class) << 8) + (cmd) + 0x40000000))
#define __DIOT(class, cmd, data)  ((int)((sizeof(data) << 16) + ((class) << 8) + (cmd) + 0x80000000u))
#define __DIOTF(class, cmd, data) ((int)((sizeof(data) << 16) + ((class) << 8) + (cmd) + 0xC0000000u))
int devctl(int filedes, int dcmd, void *dev_data_ptr, size_t n_bytes, int *dev_info_ptr);
#endif
