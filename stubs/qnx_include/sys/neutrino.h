/* STUB for syntax checking only. Real header: QNX SDP 8.0 <sys/neutrino.h>. */
#ifndef STUB_SYS_NEUTRINO_H
#define STUB_SYS_NEUTRINO_H
#include <stdint.h>
#include <stddef.h>
#include <signal.h>
#include <sys/types.h>
#ifndef EOK
#define EOK 0
#endif
struct _pulse {
    uint16_t type;
    uint16_t subtype;
    int8_t   code;
    uint8_t  zero[3];
    union sigval value;
    int32_t  scoid;
};
struct _msg_info {
    uint32_t nd, srcnd;
    pid_t    pid;
    int32_t  tid, chid, scoid, coid;
    int16_t  priority, flags;
    size_t   msglen, srcmsglen, dstmsglen;
};
#define _NTO_SIDE_CHANNEL      0x40000000
#define _PULSE_CODE_DISCONNECT (-33)
#define _PULSE_CODE_UNBLOCK    (-32)
#define _PULSE_CODE_MINAVAIL   0
#define _PULSE_CODE_MAXAVAIL   127
int  ChannelCreate(unsigned flags);
int  ChannelDestroy(int chid);
int  ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags);
int  ConnectDetach(int coid);
long MsgReceive(int chid, void *msg, size_t bytes, struct _msg_info *info);
int  MsgReply(long rcvid, long status, const void *msg, size_t bytes);
int  MsgError(long rcvid, int err);
long MsgSend(int coid, const void *smsg, size_t sbytes, void *rmsg, size_t rbytes);
int  MsgSendPulse(int coid, int priority, int code, int value);
#endif
