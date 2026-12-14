/* safety_rules.h - the independent safety channel's rule set (pure C).
 *
 * safetyd calls safety_check() every 20 ms with a pump snapshot it read itself.
 * Rules (first match wins, in this order):
 *   AIR            air flag seen on one tick
 *   OCCLUSION      pressure above limit for p_ticks consecutive ticks (default 2)
 *   OVER_INFUSION  delivered volume > VTBI + tolerance, or measured flow above
 *                  over_rate_factor x prescribed rate for over_rate_ticks ticks
 *   IMPLAUSIBLE    flow sensor disagrees with the motor-derived flow for
 *                  implaus_ticks ticks, or the reading is frozen across
 *                  frozen_samples new sensor samples while the motor runs
 *   HEARTBEAT_LOST no controller heartbeat for hb_timeout_ns (default 200 ms);
 *                  before the first heartbeat, only if the motor runs after
 *                  startup_grace_ns (1 s)
 */
#ifndef IG_SAFETY_RULES_H
#define IG_SAFETY_RULES_H
#include <stdint.h>
#include "pump_model.h"

typedef enum {
    SR_OK = 0,
    SR_AIR,
    SR_OCCLUSION,
    SR_OVER_INFUSION,
    SR_IMPLAUSIBLE,
    SR_HEARTBEAT_LOST,
    SR_COUNT
} safety_reason_t;

typedef struct {
    double   rx_rate_mlh;       /* prescribed rate                       */
    double   vtbi_ml;           /* volume to be infused                  */
    double   vol_tolerance_ml;
    double   p_limit_mmhg;
    int      p_ticks;
    uint64_t hb_timeout_ns;
    uint64_t startup_grace_ns;  /* allowed time before the first heartbeat */
    double   over_rate_factor;
    int      over_rate_ticks;
    double   implaus_abs_mlh;
    double   implaus_rel;
    int      implaus_ticks;
    int      frozen_samples;
    double   ml_per_step;       /* to convert motor rate to flow         */
} safety_cfg_t;

typedef struct {
    uint64_t start_ns;
    uint64_t last_hb_ns;
    uint32_t last_hb_seq;
    uint32_t hb_count;
    int      p_count;
    int      over_count;
    int      implaus_count;
    int      frozen_count;
    double   last_meas;
    uint32_t last_seq;
    int      have_sample;
} safety_state_t;

void safety_default_cfg(safety_cfg_t *c, double rx_rate_mlh, double vtbi_ml);
void safety_init(safety_state_t *st, uint64_t now_ns);
void safety_heartbeat(safety_state_t *st, uint32_t seq, uint64_t now_ns);
/* Evaluate all rules. detail (may be NULL) gets a human-readable reason. */
safety_reason_t safety_check(safety_state_t *st, const safety_cfg_t *c,
                             const pump_state_t *ps, uint64_t now_ns,
                             char *detail, int detail_cap);
const char *safety_reason_name(safety_reason_t r);

#endif
