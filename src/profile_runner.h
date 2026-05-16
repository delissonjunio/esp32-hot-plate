#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "pi_controller.h"

/* ------------------------------------------------------------------ */
/* Reflow profile data structures                                      */
/* ------------------------------------------------------------------ */

typedef struct {
    float    preheat_target_c;
    float    preheat_ramp_c_per_s;
    uint16_t preheat_timeout_s;

    float    soak_target_c;
    float    soak_tolerance_c;
    uint16_t soak_duration_s;
    uint16_t soak_timeout_s;

    float    reflow_target_c;
    float    reflow_ramp_c_per_s;
    float    reflow_liquidus_c;
    uint16_t reflow_hold_s;
    float    reflow_max_c;
    uint16_t reflow_timeout_s;

    float    cooling_exit_c;
    float    cooling_max_rate_c_per_s;
    uint8_t  cooling_fan_pct;
    uint16_t cooling_timeout_s;
} reflow_phase_params_t;

typedef struct {
    char                 name[24];
    uint8_t              version;
    bool                 read_only;
    reflow_phase_params_t phase;
} reflow_profile_t;

/* ------------------------------------------------------------------ */
/* Runner state                                                        */
/* ------------------------------------------------------------------ */

typedef enum {
    PHASE_IDLE = 0,
    PHASE_PREHEAT,
    PHASE_SOAK,
    PHASE_REFLOW,
    PHASE_COOLING,
    PHASE_COMPLETE,
    PHASE_ABORTED,
    PHASE_FAULT,
} reflow_phase_t;

typedef struct {
    reflow_phase_t   phase;
    float            setpoint_c;       /* current moving setpoint */
    float            elapsed_s;        /* total run time */
    float            phase_elapsed_s;  /* time in current phase */
    float            soak_hold_s;      /* seconds held in soak band */
    float            reflow_hold_s;    /* seconds held above liquidus */
    float            power_out;        /* SSR duty 0–1 */
    bool             fault;
    char             fault_msg[48];
} runner_state_t;

/* ------------------------------------------------------------------ */

extern reflow_profile_t g_profiles[];
extern int              g_profile_count;
extern int              g_selected_profile;

void runner_init(pi_controller_t *pi);
void runner_start(int profile_idx, float start_temp_c);
void runner_abort(void);

/* Call at control-loop rate (every 100 ms sim-time).
 * temp_c: current plate temperature (averaged TC1+TC2). */
void runner_step(float temp_c, float dt_s);

const runner_state_t *runner_get_state(void);
const reflow_profile_t *runner_get_profile(int idx);
