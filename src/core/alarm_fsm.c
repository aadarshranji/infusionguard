/* alarm_fsm.c - see alarm_fsm.h */
#include "alarm_fsm.h"
#include <string.h>

static const struct { const char *name; alarm_prio_t prio; int latch; } INFO[AL_COUNT] = {
    [AL_AIR]               = { "AIR_IN_LINE",       AP_HIGH,   1 },
    [AL_OCCLUSION]         = { "OCCLUSION",         AP_HIGH,   1 },
    [AL_OVER_INFUSION]     = { "OVER_INFUSION",     AP_HIGH,   1 },
    [AL_IMPLAUSIBLE]       = { "IMPLAUSIBLE_FLOW",  AP_HIGH,   1 },
    [AL_HEARTBEAT_LOST]    = { "HEARTBEAT_LOST",    AP_HIGH,   1 },
    [AL_INFUSION_COMPLETE] = { "INFUSION_COMPLETE", AP_LOW,    0 },
    [AL_AUDIT_FAULT]       = { "AUDIT_FAULT",       AP_MEDIUM, 0 },
};

void alarm_init(alarm_table_t *t) { memset(t, 0, sizeof *t); }

static int valid(alarm_id_t id) { return (int)id >= 0 && id < AL_COUNT; }

static alarm_change_t set(alarm_table_t *t, alarm_id_t id, alarm_state_t to, uint64_t now)
{
    alarm_change_t c = { 0, t->state[id], to };
    if (t->state[id] != to) {
        t->state[id] = to;
        t->since_ns[id] = now;
        c.changed = 1;
    }
    return c;
}

alarm_change_t alarm_raise(alarm_table_t *t, alarm_id_t id, uint64_t now)
{
    alarm_change_t none = { 0, AS_INACTIVE, AS_INACTIVE };
    if (!valid(id)) return none;
    alarm_state_t s = t->state[id];
    if (s == AS_INACTIVE || s == AS_LATCHED) {
        t->raise_count[id]++;
        return set(t, id, AS_ACTIVE, now);
    }
    none.from = none.to = s;
    return none;   /* already active or acked: stays as is */
}

alarm_change_t alarm_clear(alarm_table_t *t, alarm_id_t id, uint64_t now)
{
    alarm_change_t none = { 0, AS_INACTIVE, AS_INACTIVE };
    if (!valid(id)) return none;
    alarm_state_t s = t->state[id];
    if (s == AS_ACTIVE) return set(t, id, INFO[id].latch ? AS_LATCHED : AS_INACTIVE, now);
    if (s == AS_ACKED)  return set(t, id, AS_INACTIVE, now);
    none.from = none.to = s;
    return none;
}

alarm_change_t alarm_ack(alarm_table_t *t, alarm_id_t id, uint64_t now)
{
    alarm_change_t none = { 0, AS_INACTIVE, AS_INACTIVE };
    if (!valid(id)) return none;
    alarm_state_t s = t->state[id];
    if (s == AS_ACTIVE)  return set(t, id, AS_ACKED, now);
    if (s == AS_LATCHED) return set(t, id, AS_INACTIVE, now);
    none.from = none.to = s;
    return none;
}

int alarm_ack_all(alarm_table_t *t, uint64_t now)
{
    int n = 0;
    for (int i = 0; i < AL_COUNT; i++) n += alarm_ack(t, (alarm_id_t)i, now).changed;
    return n;
}

int alarm_top(const alarm_table_t *t)
{
    int best = -1, best_score = 0;
    for (int i = 0; i < AL_COUNT; i++) {
        alarm_state_t s = t->state[i];
        if (s == AS_INACTIVE) continue;
        int score = (int)INFO[i].prio * 2 + (s != AS_ACKED ? 1 : 0);
        if (score > best_score) { best_score = score; best = i; }
    }
    return best;
}

int alarm_sounding(const alarm_table_t *t)
{
    for (int i = 0; i < AL_COUNT; i++)
        if (t->state[i] == AS_ACTIVE || t->state[i] == AS_LATCHED) return 1;
    return 0;
}

const char *alarm_name(alarm_id_t id)      { return valid(id) ? INFO[id].name : "UNKNOWN"; }
alarm_prio_t alarm_priority(alarm_id_t id) { return valid(id) ? INFO[id].prio : AP_LOW; }
int alarm_latches(alarm_id_t id)           { return valid(id) ? INFO[id].latch : 0; }

const char *alarm_state_name(alarm_state_t s)
{
    switch (s) {
    case AS_INACTIVE: return "inactive";
    case AS_ACTIVE:   return "ACTIVE";
    case AS_ACKED:    return "acked";
    case AS_LATCHED:  return "LATCHED";
    }
    return "?";
}

const char *alarm_prio_name(alarm_prio_t p)
{
    return p == AP_HIGH ? "high" : p == AP_MEDIUM ? "medium" : "low";
}
