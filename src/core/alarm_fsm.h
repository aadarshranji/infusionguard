/* alarm_fsm.h - alarm table with priorities, latching and acknowledge (pure C).
 *
 * Loosely inspired by the idea of prioritised, latching alarms in medical
 * equipment standards. It does not implement or claim conformance to any standard.
 *
 * Per-alarm states:
 *   INACTIVE --raise--> ACTIVE (unacknowledged, sounding)
 *   ACTIVE   --ack----> ACKED  (still active, silenced)
 *   ACTIVE   --clear--> LATCHED if the alarm latches (HIGH priority), else INACTIVE
 *   ACKED    --clear--> INACTIVE
 *   LATCHED  --ack----> INACTIVE
 *   LATCHED  --raise--> ACTIVE
 * A latched alarm keeps showing after the cause is gone until a person acknowledges it.
 */
#ifndef IG_ALARM_FSM_H
#define IG_ALARM_FSM_H
#include <stdint.h>

typedef enum { AP_LOW = 1, AP_MEDIUM = 2, AP_HIGH = 3 } alarm_prio_t;
typedef enum { AS_INACTIVE = 0, AS_ACTIVE, AS_ACKED, AS_LATCHED } alarm_state_t;

typedef enum {
    AL_AIR = 0,
    AL_OCCLUSION,
    AL_OVER_INFUSION,
    AL_IMPLAUSIBLE,
    AL_HEARTBEAT_LOST,
    AL_INFUSION_COMPLETE,
    AL_AUDIT_FAULT,
    AL_COUNT
} alarm_id_t;

typedef struct {
    alarm_state_t state[AL_COUNT];
    uint64_t      since_ns[AL_COUNT];
    uint32_t      raise_count[AL_COUNT];
} alarm_table_t;

/* Transition result, so callers can log only real changes. */
typedef struct { int changed; alarm_state_t from, to; } alarm_change_t;

void          alarm_init(alarm_table_t *t);
alarm_change_t alarm_raise(alarm_table_t *t, alarm_id_t id, uint64_t now_ns);
alarm_change_t alarm_clear(alarm_table_t *t, alarm_id_t id, uint64_t now_ns);
alarm_change_t alarm_ack(alarm_table_t *t, alarm_id_t id, uint64_t now_ns);
int           alarm_ack_all(alarm_table_t *t, uint64_t now_ns); /* returns number changed */
/* Highest-priority alarm that is not INACTIVE, or -1. Unacked beats acked at equal priority. */
int           alarm_top(const alarm_table_t *t);
int           alarm_sounding(const alarm_table_t *t);  /* any ACTIVE or LATCHED */
const char   *alarm_name(alarm_id_t id);
alarm_prio_t  alarm_priority(alarm_id_t id);
int           alarm_latches(alarm_id_t id);
const char   *alarm_state_name(alarm_state_t s);
const char   *alarm_prio_name(alarm_prio_t p);

#endif
