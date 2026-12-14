/* ig_proto.h - messages and pulses exchanged between InfusionGuard processes.
 *
 * Every message starts with ig_hdr_t. On QNX the first 16 bits of any message
 * are the message type; the system uses values up to _IO_MAX (0x1FF and below),
 * so our types start at 0x4A00 to stay clear of them.
 */
#ifndef IG_PROTO_H
#define IG_PROTO_H
#include <stdint.h>
#include "../core/alarm_fsm.h"

/* Channel names (QNX: /dev/name/local/<name>; Linux: $IG_RUN_DIR/<name>.sock) */
#define IG_NAME_SAFETYD "ig_safetyd"
#define IG_NAME_ALARMD  "ig_alarmd"
#define IG_NAME_AUDITD  "ig_auditd"
#define IG_NAME_PUMP    "ig_pump0"   /* Linux stand-in for the /dev/pump0 resource manager */

/* Pulse codes (QNX user pulse codes must be 0.._PULSE_CODE_MAXAVAIL (127)) */
enum { IG_PULSE_TICK = 10, IG_PULSE_HEARTBEAT = 11 };

/* Priorities (QNX: 1..255, higher wins). The supervisor outranks the controller. */
enum { IG_PRIO_SAFETYD = 60, IG_PRIO_PUMPSIM = 50, IG_PRIO_FLOWCTL = 40,
       IG_PRIO_ALARMD = 30, IG_PRIO_AUDITD = 20, IG_PRIO_UI = 10 };

enum {
    IG_MSG_BASE = 0x4A00,
    IG_MSG_AUDIT_EVENT,
    IG_MSG_ALARM_RAISE,
    IG_MSG_ALARM_CLEAR,
    IG_MSG_ALARM_ACK,       /* id = -1 acknowledges all */
    IG_MSG_ALARM_QUERY,
    IG_MSG_SAFETY_REARM,
    IG_MSG_SAFETY_QUERY,
    IG_MSG_PUMP_DEVCTL      /* Linux stand-in only */
};

typedef struct { uint16_t type; uint16_t subtype; uint32_t len; } ig_hdr_t;

typedef struct {
    ig_hdr_t hdr;
    uint64_t t_ns;
    char     src[16];
    char     etype[24];
    char     text[256];
} ig_audit_msg_t;

typedef struct { uint64_t seq; char head[65]; char pad[7]; } ig_audit_reply_t;

typedef struct { ig_hdr_t hdr; int32_t id; int32_t pad; } ig_alarm_msg_t;

typedef struct {
    alarm_table_t table;
    int32_t top;        /* alarm_id_t or -1 */
    int32_t sounding;
} ig_alarm_reply_t;

typedef struct {
    int32_t  armed;
    int32_t  tripped;
    int32_t  reason;           /* safety_reason_t */
    uint32_t trips;
    uint32_t hb_count;
    uint32_t pad;
    uint64_t ticks;
    double   last_fault_to_stop_ms;
    double   last_trip_to_stop_ms;
    double   max_tick_late_ms;  /* worst lateness of the 20 ms tick, measured */
    char     detail[160];
} ig_safety_reply_t;

#endif
