/* pid.h - small PID controller with output clamping and anti-windup. */
#ifndef IG_PID_H
#define IG_PID_H

typedef struct {
    double kp, ki, kd;
    double out_min, out_max;
    double integ;
    double prev_meas;
    int    has_prev;
} pid_t_ig;

void   pid_init(pid_t_ig *c, double kp, double ki, double kd, double out_min, double out_max);
void   pid_reset(pid_t_ig *c);
/* Returns controller output; dt in seconds. Derivative acts on measurement. */
double pid_update(pid_t_ig *c, double setpoint, double meas, double dt);

#endif
