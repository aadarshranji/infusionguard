/* pump_model.h - simulated syringe infusion pump mechanism (pure C, no OS calls).
 *
 * Teaching simulation only. The numbers are chosen so that faults show up within
 * about a second on screen, not to match any real product.
 *
 * Physics:
 *   motor (steps/s) -> plunger -> syringe outflow Q_in (mL/h)
 *   line pressure P (mmHg): dP/dt = (Q_in - Q_out) / C,  Q_out = P / R
 *   occlusion multiplies R, so P climbs.
 *   inline flow sensor (upstream) reports Q_in plus noise every 10 ms.
 *   air-in-line detector reports a bubble flag.
 */
#ifndef IG_PUMP_MODEL_H
#define IG_PUMP_MODEL_H
#include <stdint.h>

/* Fault bits (injected by the fault tool). */
enum {
    PUMP_FAULT_OCCLUSION = 1u << 0, /* downstream line blocked              */
    PUMP_FAULT_AIR       = 1u << 1, /* air bubble at the detector           */
    PUMP_FAULT_STUCK     = 1u << 2, /* flow sensor output frozen            */
    PUMP_FAULT_RUNAWAY   = 1u << 3, /* motor ignores commands, runs 3x fast */
    PUMP_FAULT_SLIP      = 1u << 4, /* plunger disengaged: motor turns, no flow */
    PUMP_FAULT_HANG_MARK = 1u << 5  /* no physical effect: timestamps a controller hang */
};

/* Snapshot shared with every reader (resource manager reply payload). */
typedef struct {
    uint64_t t_ns;            /* monotonic time of this snapshot            */
    double   cmd_rate_sps;    /* commanded motor rate, steps/s              */
    double   motor_rate_sps;  /* actual motor rate, steps/s                 */
    double   flow_true_mlh;   /* real syringe outflow (truth, for display)  */
    double   flow_meas_mlh;   /* flow sensor reading                        */
    double   pressure_mmhg;   /* downstream line pressure                   */
    double   volume_ml;       /* delivered volume                           */
    double   syringe_ml;      /* remaining in syringe                       */
    uint32_t flow_seq;        /* increments on every new sensor sample      */
    uint32_t air;             /* 1 = bubble detected                        */
    uint32_t faults;          /* active PUMP_FAULT_* bits                   */
    uint32_t estop;           /* 1 = emergency stop latched                 */
    uint64_t fault_t_ns;      /* when the most recent fault was injected    */
    uint64_t estop_t_ns;      /* when the e-stop latched                    */
    uint32_t estop_src;       /* who requested it (PUMP_SRC_*)              */
    uint32_t pad;
} pump_state_t;

enum { PUMP_SRC_NONE = 0, PUMP_SRC_SAFETYD = 1, PUMP_SRC_OPERATOR = 2, PUMP_SRC_FLOWCTL = 3 };

typedef struct {
    double ml_per_step;     /* 0.0001 mL (0.1 uL) per motor step     */
    double max_rate_sps;    /* motor limit                            */
    double motor_tau_s;     /* motor first-order lag                  */
    double compliance;      /* C, mL per mmHg                         */
    double r_line;          /* R, mmHg per (mL/h)                     */
    double occl_factor;     /* R multiplier when occluded             */
    double syringe_full_ml; /* starting syringe volume                */
    double sensor_period_s; /* flow sensor sample period              */
} pump_params_t;

typedef struct {
    pump_params_t p;
    pump_state_t  s;
    double   runaway_target_sps;
    double   sensor_accum_s;
    uint64_t last_ns;       /* time the model was last advanced to   */
    uint32_t rng;
    int      started;
} pump_model_t;

void   pump_default_params(pump_params_t *p);
void   pump_init(pump_model_t *m, const pump_params_t *p, uint64_t now_ns);
/* Advance physics to now_ns (1 ms sub-steps). */
void   pump_advance(pump_model_t *m, uint64_t now_ns);
/* Commands. All advance the model to now_ns first. */
int    pump_set_rate(pump_model_t *m, double steps_per_s, uint64_t now_ns); /* -1 if e-stopped */
void   pump_inject(pump_model_t *m, uint32_t fault_bits, uint64_t now_ns);
void   pump_estop(pump_model_t *m, uint32_t src, uint64_t now_ns);
void   pump_reset(pump_model_t *m, uint64_t now_ns);   /* clears faults and e-stop */
void   pump_get(pump_model_t *m, uint64_t now_ns, pump_state_t *out);

/* Unit helpers */
double pump_sps_to_mlh(const pump_params_t *p, double sps);
double pump_mlh_to_sps(const pump_params_t *p, double mlh);
/* One-line text status (what `cat /dev/pump0` prints). Returns length. */
int    pump_format_text(const pump_state_t *s, char *buf, int cap);
const char *pump_fault_name(uint32_t bit);

#endif
