/* pump_model.c - see pump_model.h */
#include "pump_model.h"
#include <stdio.h>
#include <string.h>

#define NS_PER_S 1000000000ull

void pump_default_params(pump_params_t *p)
{
    p->ml_per_step     = 0.0001;
    p->max_rate_sps    = 20000.0;  /* 7200 mL/h */
    p->motor_tau_s     = 0.030;
    p->compliance      = 1.0e-4;
    p->r_line          = 0.4;      /* 120 mL/h -> 48 mmHg */
    p->occl_factor     = 200.0;
    p->syringe_full_ml = 50.0;
    p->sensor_period_s = 0.010;
}

double pump_sps_to_mlh(const pump_params_t *p, double sps) { return sps * p->ml_per_step * 3600.0; }
double pump_mlh_to_sps(const pump_params_t *p, double mlh) { return mlh / (p->ml_per_step * 3600.0); }

static double noise(pump_model_t *m)   /* uniform in [-1, 1], xorshift32 */
{
    uint32_t x = m->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    m->rng = x;
    return ((double)(x & 0xFFFFFF) / (double)0xFFFFFF) * 2.0 - 1.0;
}

void pump_init(pump_model_t *m, const pump_params_t *p, uint64_t now_ns)
{
    memset(m, 0, sizeof *m);
    m->p = *p;
    m->s.syringe_ml = p->syringe_full_ml;
    m->s.t_ns = now_ns;
    m->last_ns = now_ns;
    m->rng = 0x1234567u;
    m->started = 1;
}

static void step(pump_model_t *m, double dt)
{
    pump_params_t *p = &m->p;
    pump_state_t *s = &m->s;

    /* Motor: first-order lag towards target; e-stop holds it at zero. */
    double target = s->cmd_rate_sps;
    if (s->faults & PUMP_FAULT_RUNAWAY) target = m->runaway_target_sps;
    if (s->estop) target = 0.0;
    if (target > p->max_rate_sps) target = p->max_rate_sps;
    if (target < 0.0) target = 0.0;
    s->motor_rate_sps += (target - s->motor_rate_sps) * (dt / (p->motor_tau_s + dt));
    if (s->estop) s->motor_rate_sps = 0.0;

    /* Syringe outflow. */
    double q_in = pump_sps_to_mlh(p, s->motor_rate_sps);
    if (s->faults & PUMP_FAULT_SLIP) q_in = 0.0;
    if (s->syringe_ml <= 0.0) { q_in = 0.0; s->syringe_ml = 0.0; }
    s->flow_true_mlh = q_in;
    double dv = q_in / 3600.0 * dt;
    s->volume_ml += dv;
    s->syringe_ml -= dv;

    /* Line pressure. */
    double r = p->r_line * ((s->faults & PUMP_FAULT_OCCLUSION) ? p->occl_factor : 1.0);
    double q_out = s->pressure_mmhg / r;                  /* mL/h */
    s->pressure_mmhg += ((q_in - q_out) / 3600.0) / p->compliance * dt;
    if (s->pressure_mmhg < 0.0) s->pressure_mmhg = 0.0;

    /* Sensors sample every sensor_period_s. */
    m->sensor_accum_s += dt;
    if (m->sensor_accum_s + 1e-12 >= p->sensor_period_s) {
        m->sensor_accum_s -= p->sensor_period_s;
        s->flow_seq++;
        if (!(s->faults & PUMP_FAULT_STUCK))
            s->flow_meas_mlh = q_in * (1.0 + 0.005 * noise(m)) + 0.2 * noise(m);
        if (s->flow_meas_mlh < 0.0) s->flow_meas_mlh = 0.0;
        s->air = (s->faults & PUMP_FAULT_AIR) ? 1u : 0u;
    }
}

void pump_advance(pump_model_t *m, uint64_t now_ns)
{
    if (now_ns <= m->last_ns) return;
    uint64_t gap = now_ns - m->last_ns;
    if (gap > 10ull * NS_PER_S) {           /* never spin for long: skip far gaps */
        m->last_ns = now_ns - 10ull * NS_PER_S;
        gap = 10ull * NS_PER_S;
    }
    const uint64_t sub = 1000000ull;        /* 1 ms */
    while (gap >= sub) {
        step(m, 0.001);
        gap -= sub;
        m->last_ns += sub;
    }
    m->s.t_ns = m->last_ns;
}

int pump_set_rate(pump_model_t *m, double sps, uint64_t now_ns)
{
    pump_advance(m, now_ns);
    if (m->s.estop) return -1;
    if (sps < 0.0) sps = 0.0;
    if (sps > m->p.max_rate_sps) sps = m->p.max_rate_sps;
    m->s.cmd_rate_sps = sps;
    return 0;
}

void pump_inject(pump_model_t *m, uint32_t bits, uint64_t now_ns)
{
    pump_advance(m, now_ns);
    if ((bits & PUMP_FAULT_RUNAWAY) && !(m->s.faults & PUMP_FAULT_RUNAWAY)) {
        double base = m->s.cmd_rate_sps > 100.0 ? m->s.cmd_rate_sps : 100.0;
        m->runaway_target_sps = base * 3.0;
    }
    m->s.faults |= bits;
    m->s.fault_t_ns = now_ns;
}

void pump_estop(pump_model_t *m, uint32_t src, uint64_t now_ns)
{
    pump_advance(m, now_ns);
    if (!m->s.estop) {
        m->s.estop = 1;
        m->s.estop_t_ns = now_ns;
        m->s.estop_src = src;
    }
    m->s.cmd_rate_sps = 0.0;
    m->s.motor_rate_sps = 0.0;   /* power to the motor is cut */
    m->s.flow_true_mlh = 0.0;
}

void pump_reset(pump_model_t *m, uint64_t now_ns)
{
    pump_advance(m, now_ns);
    m->s.faults = 0;
    m->s.estop = 0;
    m->s.estop_src = PUMP_SRC_NONE;
    m->s.cmd_rate_sps = 0.0;
    m->s.air = 0;
    m->runaway_target_sps = 0.0;
}

void pump_get(pump_model_t *m, uint64_t now_ns, pump_state_t *out)
{
    pump_advance(m, now_ns);
    *out = m->s;
}

const char *pump_fault_name(uint32_t bit)
{
    switch (bit) {
    case PUMP_FAULT_OCCLUSION: return "occlusion";
    case PUMP_FAULT_AIR:       return "air";
    case PUMP_FAULT_STUCK:     return "stuck_sensor";
    case PUMP_FAULT_RUNAWAY:   return "runaway";
    case PUMP_FAULT_SLIP:      return "slip";
    case PUMP_FAULT_HANG_MARK: return "hang";
    default:                   return "unknown";
    }
}

int pump_format_text(const pump_state_t *s, char *buf, int cap)
{
    char faults[96] = "";
    int n = 0;
    for (uint32_t b = 1; b <= PUMP_FAULT_HANG_MARK; b <<= 1) {
        if (s->faults & b)
            n += snprintf(faults + n, sizeof faults - (size_t)n, "%s%s", n ? "," : "", pump_fault_name(b));
        if (n >= (int)sizeof faults) break;
    }
    return snprintf(buf, (size_t)cap,
        "flow_meas=%.1f mL/h flow_true=%.1f mL/h pressure=%.0f mmHg volume=%.3f mL "
        "syringe=%.2f mL motor=%.0f sps air=%u estop=%u faults=%s\n",
        s->flow_meas_mlh, s->flow_true_mlh, s->pressure_mmhg, s->volume_ml,
        s->syringe_ml, s->motor_rate_sps, s->air, s->estop, n ? faults : "none");
}
