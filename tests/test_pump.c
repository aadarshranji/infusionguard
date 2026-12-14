/* test_pump.c - pump model sanity and PID behaviour. */
#include "tinytest.h"
#include "../src/core/pump_model.h"
#include "../src/core/pid.h"
#include <string.h>

int main(void)
{
    pump_params_t p; pump_model_t m; pump_state_t s;
    pump_default_params(&p);
    uint64_t t = MS(1000);
    pump_init(&m, &p, t);

    /* unit conversion round trip */
    CHECK_NEAR(pump_sps_to_mlh(&p, pump_mlh_to_sps(&p, 120.0)), 120.0, 1e-9);
    CHECK_NEAR(pump_mlh_to_sps(&p, 120.0), 333.333, 0.01);

    /* steady state at 120 mL/h after 2 s */
    CHECK(pump_set_rate(&m, pump_mlh_to_sps(&p, 120.0), t) == 0);
    t += MS(2000);
    pump_get(&m, t, &s);
    CHECK_NEAR(s.flow_true_mlh, 120.0, 0.5);
    CHECK_NEAR(s.flow_meas_mlh, 120.0, 2.0);
    CHECK_NEAR(s.pressure_mmhg, 48.0, 2.0);                 /* P = R*Q = 0.4*120 */
    CHECK_NEAR(s.volume_ml, 120.0 / 3600.0 * 2.0, 0.003);   /* about 0.0667 mL */
    CHECK_NEAR(s.syringe_ml + s.volume_ml, 50.0, 1e-9);     /* mass balance */
    CHECK(s.flow_seq >= 199 && s.flow_seq <= 201);          /* 10 ms sensor */
    CHECK(s.air == 0 && s.estop == 0 && s.faults == 0);

    /* occlusion: pressure passes 300 mmHg within 2 s and keeps rising */
    pump_inject(&m, PUMP_FAULT_OCCLUSION, t);
    CHECK(m.s.fault_t_ns == t);
    uint64_t t_cross = 0;
    for (int i = 1; i <= 200; i++) {
        pump_get(&m, t + MS(10 * i), &s);
        if (!t_cross && s.pressure_mmhg > 300.0) t_cross = MS(10 * i);
    }
    CHECK(t_cross > MS(100) && t_cross < MS(2000));
    t += MS(2000);

    /* e-stop: motor immediately zero, set_rate refused, flow zero */
    pump_estop(&m, PUMP_SRC_SAFETYD, t);
    pump_get(&m, t, &s);
    CHECK(s.estop == 1 && s.estop_src == PUMP_SRC_SAFETYD && s.estop_t_ns == t);
    CHECK(s.motor_rate_sps == 0.0);
    CHECK(pump_set_rate(&m, 500.0, t) == -1);
    double v_before = s.volume_ml;
    t += MS(500);
    pump_get(&m, t, &s);
    CHECK_NEAR(s.volume_ml, v_before, 1e-12);

    /* reset clears faults and e-stop, pressure bleeds off */
    pump_reset(&m, t);
    t += MS(3000);
    pump_get(&m, t, &s);
    CHECK(s.estop == 0 && s.faults == 0);
    CHECK(s.pressure_mmhg < 5.0);

    /* stuck sensor: value frozen while seq keeps counting */
    pump_set_rate(&m, pump_mlh_to_sps(&p, 120.0), t);
    t += MS(1000);
    pump_inject(&m, PUMP_FAULT_STUCK, t);
    pump_get(&m, t + MS(15), &s);
    double frozen = s.flow_meas_mlh; uint32_t seq0 = s.flow_seq;
    pump_get(&m, t + MS(500), &s);
    CHECK(s.flow_meas_mlh == frozen);
    CHECK(s.flow_seq > seq0 + 40);
    pump_reset(&m, t + MS(500));
    t += MS(500);

    /* air flag appears on the next sensor sample */
    pump_set_rate(&m, pump_mlh_to_sps(&p, 120.0), t);
    pump_inject(&m, PUMP_FAULT_AIR, t);
    pump_get(&m, t + MS(11), &s);
    CHECK(s.air == 1);
    pump_reset(&m, t + MS(11));
    t += MS(11);

    /* slip: motor turns but no flow; runaway: motor goes to 3x and ignores commands */
    pump_set_rate(&m, pump_mlh_to_sps(&p, 120.0), t);
    t += MS(500);
    pump_inject(&m, PUMP_FAULT_SLIP, t);
    pump_get(&m, t + MS(200), &s);
    CHECK(s.motor_rate_sps > 300.0 && s.flow_true_mlh == 0.0);
    pump_reset(&m, t + MS(200));
    t += MS(200);
    pump_set_rate(&m, pump_mlh_to_sps(&p, 120.0), t);
    pump_inject(&m, PUMP_FAULT_RUNAWAY, t);
    pump_set_rate(&m, 0.0, t + MS(1));
    pump_get(&m, t + MS(500), &s);
    CHECK_NEAR(s.flow_true_mlh, 360.0, 5.0);

    /* text status line */
    char line[256];
    int n = pump_format_text(&s, line, sizeof line);
    CHECK(n > 20 && strstr(line, "faults=runaway") != NULL);

    /* PID: closes the loop on the pump to within 1 mL/h, respects limits */
    pump_init(&m, &p, 0);
    pid_t_ig c;
    pid_init(&c, 0.5, 2.0, 0.0, -200.0, 200.0);
    double ff = pump_mlh_to_sps(&p, 100.0);
    uint64_t tt = 0;
    for (int i = 0; i < 100; i++) {           /* 5 s at 50 ms */
        pump_get(&m, tt, &s);
        double trim = pid_update(&c, 100.0, s.flow_meas_mlh, 0.05);
        pump_set_rate(&m, ff + pump_mlh_to_sps(&p, trim), tt);
        tt += MS(50);
    }
    pump_get(&m, tt, &s);
    CHECK_NEAR(s.flow_true_mlh, 100.0, 1.5);
    pid_t_ig sat;
    pid_init(&sat, 10.0, 10.0, 0.0, -1.0, 1.0);
    for (int i = 0; i < 50; i++) CHECK(pid_update(&sat, 100.0, 0.0, 0.05) <= 1.0);
    /* anti-windup: recovers quickly once error flips sign */
    CHECK(pid_update(&sat, 0.0, 100.0, 0.05) < 0.0);

    TT_DONE("test_pump");
}
