/* pid.c - see pid.h */
#include "pid.h"

void pid_init(pid_t_ig *c, double kp, double ki, double kd, double out_min, double out_max)
{
    c->kp = kp; c->ki = ki; c->kd = kd;
    c->out_min = out_min; c->out_max = out_max;
    pid_reset(c);
}

void pid_reset(pid_t_ig *c)
{
    c->integ = 0.0;
    c->prev_meas = 0.0;
    c->has_prev = 0;
}

double pid_update(pid_t_ig *c, double sp, double meas, double dt)
{
    double err = sp - meas;
    double d = 0.0;
    if (c->has_prev && dt > 0.0) d = -(meas - c->prev_meas) / dt;
    c->prev_meas = meas;
    c->has_prev = 1;

    double candidate = c->integ + c->ki * err * dt;
    double out = c->kp * err + candidate + c->kd * d;
    /* Anti-windup: only keep the new integral if it does not push further into saturation. */
    if (out > c->out_max) {
        out = c->out_max;
        if (err < 0.0) c->integ = candidate;
    } else if (out < c->out_min) {
        out = c->out_min;
        if (err > 0.0) c->integ = candidate;
    } else {
        c->integ = candidate;
    }
    return out;
}
