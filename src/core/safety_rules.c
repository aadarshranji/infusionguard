/* safety_rules.c - see safety_rules.h */
#include "safety_rules.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

void safety_default_cfg(safety_cfg_t *c, double rx, double vtbi)
{
    memset(c, 0, sizeof *c);
    c->rx_rate_mlh      = rx;
    c->vtbi_ml          = vtbi;
    c->vol_tolerance_ml = 0.5;
    c->p_limit_mmhg     = 300.0;
    c->p_ticks          = 2;
    c->hb_timeout_ns    = 200000000ull;   /* 200 ms */
    c->startup_grace_ns = 1000000000ull;  /* 1 s    */
    c->over_rate_factor = 1.25;
    c->over_rate_ticks  = 10;             /* 200 ms at 20 ms ticks */
    c->implaus_abs_mlh  = 5.0;
    c->implaus_rel      = 0.15;
    c->implaus_ticks    = 5;              /* 100 ms */
    c->frozen_samples   = 10;             /* 10 new samples at 10 ms = 100 ms */
    c->ml_per_step      = 0.0001;
}

void safety_init(safety_state_t *st, uint64_t now_ns)
{
    memset(st, 0, sizeof *st);
    st->start_ns = now_ns;
}

void safety_heartbeat(safety_state_t *st, uint32_t seq, uint64_t now_ns)
{
    st->last_hb_ns = now_ns;
    st->last_hb_seq = seq;
    st->hb_count++;
}

const char *safety_reason_name(safety_reason_t r)
{
    static const char *names[SR_COUNT] = {
        "OK", "AIR_IN_LINE", "OCCLUSION", "OVER_INFUSION", "IMPLAUSIBLE_FLOW", "HEARTBEAT_LOST"
    };
    return (r >= 0 && r < SR_COUNT) ? names[r] : "UNKNOWN";
}

#define SAY(...) do { if (detail) snprintf(detail, (size_t)detail_cap, __VA_ARGS__); } while (0)

safety_reason_t safety_check(safety_state_t *st, const safety_cfg_t *c,
                             const pump_state_t *ps, uint64_t now_ns,
                             char *detail, int detail_cap)
{
    if (detail && detail_cap > 0) detail[0] = '\0';
    int motor_on = ps->motor_rate_sps > 1.0;

    /* Update counters for every rule first, so each rule sees consistent history. */
    st->p_count = (ps->pressure_mmhg > c->p_limit_mmhg) ? st->p_count + 1 : 0;

    st->over_count = (ps->flow_meas_mlh > c->rx_rate_mlh * c->over_rate_factor &&
                      c->rx_rate_mlh > 0.0) ? st->over_count + 1 : 0;

    double expected = ps->motor_rate_sps * c->ml_per_step * 3600.0;
    double tol = fmax(c->implaus_abs_mlh, c->implaus_rel * expected);
    st->implaus_count = (motor_on && fabs(ps->flow_meas_mlh - expected) > tol) ? st->implaus_count + 1 : 0;

    if (st->have_sample && ps->flow_seq != st->last_seq) {
        uint32_t fresh = ps->flow_seq - st->last_seq;   /* new samples since last tick */
        if (motor_on && ps->flow_meas_mlh == st->last_meas) st->frozen_count += (int)fresh;
        else st->frozen_count = 0;
    }
    if (!motor_on) st->frozen_count = 0;
    st->last_meas = ps->flow_meas_mlh;
    st->last_seq = ps->flow_seq;
    st->have_sample = 1;

    if (ps->air) {
        SAY("air detected in line");
        return SR_AIR;
    }
    if (st->p_count >= c->p_ticks) {
        SAY("pressure %.0f mmHg above %.0f for %d ticks", ps->pressure_mmhg, c->p_limit_mmhg, st->p_count);
        return SR_OCCLUSION;
    }
    if (ps->volume_ml > c->vtbi_ml + c->vol_tolerance_ml) {
        SAY("volume %.3f mL exceeds VTBI %.3f + %.2f mL", ps->volume_ml, c->vtbi_ml, c->vol_tolerance_ml);
        return SR_OVER_INFUSION;
    }
    if (st->over_count >= c->over_rate_ticks) {
        SAY("flow %.1f mL/h above %.0f%% of prescribed %.1f for %d ticks",
            ps->flow_meas_mlh, c->over_rate_factor * 100.0, c->rx_rate_mlh, st->over_count);
        return SR_OVER_INFUSION;
    }
    if (st->implaus_count >= c->implaus_ticks) {
        SAY("sensor %.1f mL/h vs motor-derived %.1f mL/h for %d ticks",
            ps->flow_meas_mlh, expected, st->implaus_count);
        return SR_IMPLAUSIBLE;
    }
    if (st->frozen_count >= c->frozen_samples) {
        SAY("flow reading frozen at %.3f mL/h for %d samples while motor runs",
            ps->flow_meas_mlh, st->frozen_count);
        return SR_IMPLAUSIBLE;
    }
    /* Before the first heartbeat the controller may still be starting: only a
     * motor that runs with no controller at all (after the grace period) trips. */
    int hb_lost;
    if (st->hb_count)
        hb_lost = now_ns > st->last_hb_ns && now_ns - st->last_hb_ns > c->hb_timeout_ns;
    else
        hb_lost = motor_on && now_ns > st->start_ns + c->startup_grace_ns;
    if (hb_lost) {
        SAY("no controller heartbeat for %.0f ms",
            (double)(now_ns - (st->hb_count ? st->last_hb_ns : st->start_ns)) / 1e6);
        return SR_HEARTBEAT_LOST;
    }
    return SR_OK;
}
