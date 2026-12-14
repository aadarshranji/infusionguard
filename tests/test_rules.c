/* test_rules.c - safety rule set. */
#include "tinytest.h"
#include "../src/core/safety_rules.h"
#include <string.h>

static pump_state_t normal(void)
{
    pump_state_t s;
    memset(&s, 0, sizeof s);
    s.motor_rate_sps = 333.33;   /* 120 mL/h */
    s.flow_meas_mlh = 120.0;
    s.pressure_mmhg = 48.0;
    s.volume_ml = 1.0;
    return s;
}

/* Run one tick with a fresh sensor sample (seq+1, small varying noise). */
static safety_reason_t tick(safety_state_t *st, safety_cfg_t *c, pump_state_t *s, uint64_t now, int vary)
{
    static double wobble = 0.0;
    s->flow_seq += 2;
    if (vary) { wobble = (wobble > 0) ? -0.3 : 0.3; s->flow_meas_mlh += wobble; }
    return safety_check(st, c, s, now, NULL, 0);
}

int main(void)
{
    safety_cfg_t c; safety_state_t st; char d[160];
    safety_default_cfg(&c, 120.0, 50.0);
    uint64_t t = MS(10000);

    /* normal operation with heartbeats: no trip */
    safety_init(&st, t);
    pump_state_t s = normal();
    for (int i = 0; i < 50; i++) {
        t += MS(20);
        if (i % 2 == 0) safety_heartbeat(&st, (uint32_t)i, t);
        CHECK(tick(&st, &c, &s, t, 1) == SR_OK);
    }

    /* occlusion needs 2 consecutive ticks over the limit */
    s.pressure_mmhg = 350.0;
    safety_heartbeat(&st, 100, t);
    CHECK(tick(&st, &c, &s, t + MS(20), 1) == SR_OK);
    CHECK(safety_check(&st, &c, &s, t + MS(40), d, sizeof d) == SR_OCCLUSION);
    CHECK(strstr(d, "pressure") != NULL);
    /* one spike then back to normal does not trip */
    safety_init(&st, t); safety_heartbeat(&st, 1, t);
    s = normal(); s.pressure_mmhg = 350.0;
    CHECK(tick(&st, &c, &s, t + MS(20), 1) == SR_OK);
    s.pressure_mmhg = 50.0;
    CHECK(tick(&st, &c, &s, t + MS(40), 1) == SR_OK);
    s.pressure_mmhg = 350.0;
    CHECK(tick(&st, &c, &s, t + MS(60), 1) == SR_OK);

    /* air trips on the first tick */
    safety_init(&st, t); safety_heartbeat(&st, 1, t);
    s = normal(); s.air = 1;
    CHECK(tick(&st, &c, &s, t + MS(20), 1) == SR_AIR);

    /* over-infusion by volume */
    safety_init(&st, t); safety_heartbeat(&st, 1, t);
    s = normal(); s.volume_ml = 50.6;
    CHECK(tick(&st, &c, &s, t + MS(20), 1) == SR_OVER_INFUSION);
    s.volume_ml = 50.4;   /* inside tolerance */
    CHECK(tick(&st, &c, &s, t + MS(40), 1) == SR_OK);

    /* over-infusion by rate: 3x flow, motor agrees (runaway), trips after 10 ticks */
    safety_init(&st, t);
    s = normal(); s.motor_rate_sps = 1000.0; s.flow_meas_mlh = 360.0;
    int trip_at = -1;
    for (int i = 1; i <= 20 && trip_at < 0; i++) {
        safety_heartbeat(&st, (uint32_t)i, t + MS(20 * i));
        if (tick(&st, &c, &s, t + MS(20 * i), 1) == SR_OVER_INFUSION) trip_at = i;
    }
    CHECK(trip_at == 10);

    /* implausible: motor says 120 mL/h, sensor says 0 (drive slip), 5 ticks */
    safety_init(&st, t);
    s = normal(); s.flow_meas_mlh = 0.0;
    trip_at = -1;
    for (int i = 1; i <= 20 && trip_at < 0; i++) {
        safety_heartbeat(&st, (uint32_t)i, t + MS(20 * i));
        s.flow_seq += 2;
        if (safety_check(&st, &c, &s, t + MS(20 * i), d, sizeof d) == SR_IMPLAUSIBLE) trip_at = i;
    }
    CHECK(trip_at == 5);
    CHECK(strstr(d, "motor-derived") != NULL);

    /* implausible: frozen (stuck) reading while samples keep arriving */
    safety_init(&st, t);
    s = normal();
    trip_at = -1;
    for (int i = 1; i <= 20 && trip_at < 0; i++) {
        safety_heartbeat(&st, (uint32_t)i, t + MS(20 * i));
        s.flow_seq += 2;                 /* value identical every time */
        if (safety_check(&st, &c, &s, t + MS(20 * i), d, sizeof d) == SR_IMPLAUSIBLE) trip_at = i;
    }
    CHECK(trip_at == 6);                 /* first tick sets the baseline, then 5 ticks x 2 samples */
    CHECK(strstr(d, "frozen") != NULL);
    /* frozen value while motor is off is fine */
    safety_init(&st, t); s = normal(); s.motor_rate_sps = 0.0; s.flow_meas_mlh = 0.0;
    int any = 0;
    for (int i = 1; i <= 20; i++) { safety_heartbeat(&st, i, t + MS(20 * i)); s.flow_seq += 2;
        any |= safety_check(&st, &c, &s, t + MS(20 * i), NULL, 0) != SR_OK; }
    CHECK(!any);

    /* heartbeat loss: 200 ms without a heartbeat */
    safety_init(&st, t);
    s = normal();
    safety_heartbeat(&st, 1, t);
    CHECK(tick(&st, &c, &s, t + MS(180), 1) == SR_OK);
    CHECK(tick(&st, &c, &s, t + MS(200), 1) == SR_OK);
    CHECK(safety_check(&st, &c, &s, t + MS(201), d, sizeof d) == SR_HEARTBEAT_LOST);
    CHECK(strstr(d, "heartbeat") != NULL);
    /* startup grace: no heartbeat ever, trips only after 1 s */
    safety_init(&st, t);
    CHECK(tick(&st, &c, &s, t + MS(900), 1) == SR_OK);
    CHECK(tick(&st, &c, &s, t + MS(1001), 1) == SR_HEARTBEAT_LOST);
    /* no heartbeat yet but motor off (controller still starting): never trips */
    safety_init(&st, t);
    { pump_state_t off = normal(); off.motor_rate_sps = 0.0; off.flow_meas_mlh = 0.0;
      CHECK(safety_check(&st, &c, &off, t + MS(5000), NULL, 0) == SR_OK); }

    /* priority order: air beats occlusion */
    safety_init(&st, t); safety_heartbeat(&st, 1, t);
    s = normal(); s.air = 1; s.pressure_mmhg = 400;
    tick(&st, &c, &s, t + MS(20), 1);
    CHECK(tick(&st, &c, &s, t + MS(40), 1) == SR_AIR);

    CHECK(strcmp(safety_reason_name(SR_OCCLUSION), "OCCLUSION") == 0);
    TT_DONE("test_rules");
}
