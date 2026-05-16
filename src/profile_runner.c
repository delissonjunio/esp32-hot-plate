#include "profile_runner.h"
#include "hal.h"
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* Factory profiles                                                    */
/* ------------------------------------------------------------------ */

reflow_profile_t g_profiles[] = {
    {
        .name      = "SAC305",
        .version   = 1,
        .read_only = true,
        .phase = {
            .preheat_target_c    = 150.0f,
            .preheat_ramp_c_per_s = 1.5f,
            .preheat_timeout_s   = 120,
            .soak_target_c       = 160.0f,
            .soak_tolerance_c    = 5.0f,
            .soak_duration_s     = 90,
            .soak_timeout_s      = 180,
            .reflow_target_c     = 250.0f,
            .reflow_ramp_c_per_s = 2.0f,
            .reflow_liquidus_c   = 217.0f,
            .reflow_hold_s       = 30,
            .reflow_max_c        = 260.0f,
            .reflow_timeout_s    = 120,
            .cooling_exit_c      = 50.0f,
            .cooling_max_rate_c_per_s = 4.0f,
            .cooling_fan_pct     = 80,
            .cooling_timeout_s   = 240,
        },
    },
    {
        .name      = "SnPb",
        .version   = 1,
        .read_only = true,
        .phase = {
            .preheat_target_c    = 130.0f,
            .preheat_ramp_c_per_s = 1.2f,
            .preheat_timeout_s   = 120,
            .soak_target_c       = 150.0f,
            .soak_tolerance_c    = 5.0f,
            .soak_duration_s     = 60,
            .soak_timeout_s      = 150,
            .reflow_target_c     = 210.0f,
            .reflow_ramp_c_per_s = 1.5f,
            .reflow_liquidus_c   = 183.0f,
            .reflow_hold_s       = 30,
            .reflow_max_c        = 230.0f,
            .reflow_timeout_s    = 120,
            .cooling_exit_c      = 50.0f,
            .cooling_max_rate_c_per_s = 3.0f,
            .cooling_fan_pct     = 70,
            .cooling_timeout_s   = 240,
        },
    },
    {
        .name      = "LowTemp",
        .version   = 1,
        .read_only = true,
        .phase = {
            .preheat_target_c    = 100.0f,
            .preheat_ramp_c_per_s = 1.0f,
            .preheat_timeout_s   = 120,
            .soak_target_c       = 130.0f,
            .soak_tolerance_c    = 5.0f,
            .soak_duration_s     = 60,
            .soak_timeout_s      = 150,
            .reflow_target_c     = 165.0f,
            .reflow_ramp_c_per_s = 1.2f,
            .reflow_liquidus_c   = 138.0f,
            .reflow_hold_s       = 30,
            .reflow_max_c        = 180.0f,
            .reflow_timeout_s    = 120,
            .cooling_exit_c      = 40.0f,
            .cooling_max_rate_c_per_s = 2.5f,
            .cooling_fan_pct     = 60,
            .cooling_timeout_s   = 240,
        },
    },
};

int g_profile_count    = 3;
int g_selected_profile = 0;

/* ------------------------------------------------------------------ */

static pi_controller_t  *s_pi    = NULL;
static runner_state_t    s_state = {0};
static reflow_profile_t *s_prof  = NULL;

void runner_init(pi_controller_t *pi) {
    s_pi = pi;
    memset(&s_state, 0, sizeof(s_state));
    s_state.phase = PHASE_IDLE;
}

void runner_start(int profile_idx) {
    if (profile_idx < 0 || profile_idx >= g_profile_count) return;
    s_prof = &g_profiles[profile_idx];
    pi_reset(s_pi);
    memset(&s_state, 0, sizeof(s_state));
    s_state.phase      = PHASE_PREHEAT;
    s_state.setpoint_c = s_prof->phase.preheat_target_c * 0.0f; /* start from ambient */
}

void runner_abort(void) {
    s_state.phase = PHASE_ABORTED;
    hal_ssr_set_duty(0.0f);
    hal_fan_set_pct(0);
}

/* ------------------------------------------------------------------ */

static void set_fault(const char *msg) {
    s_state.phase = PHASE_FAULT;
    s_state.fault = true;
    strncpy(s_state.fault_msg, msg, sizeof(s_state.fault_msg) - 1);
    hal_ssr_set_duty(0.0f);
    hal_fan_set_pct(100);
}

void runner_step(float temp_c, float dt_s) {
    if (s_state.phase == PHASE_IDLE    ||
        s_state.phase == PHASE_COMPLETE||
        s_state.phase == PHASE_ABORTED ||
        s_state.phase == PHASE_FAULT) {
        hal_ssr_set_duty(0.0f);
        return;
    }

    const reflow_phase_params_t *p = &s_prof->phase;
    s_state.elapsed_s       += dt_s;
    s_state.phase_elapsed_s += dt_s;

    switch (s_state.phase) {

    /* ---- PREHEAT ---- */
    case PHASE_PREHEAT: {
        /* Ramp setpoint toward preheat_target_c */
        float new_sp = s_state.setpoint_c + p->preheat_ramp_c_per_s * dt_s;
        s_state.setpoint_c = (new_sp < p->preheat_target_c) ? new_sp : p->preheat_target_c;

        float duty = pi_step(s_pi, s_state.setpoint_c, temp_c, dt_s);
        hal_ssr_set_duty(duty);
        s_state.power_out = duty;

        if (s_state.phase_elapsed_s >= p->preheat_timeout_s) {
            set_fault("Preheat timeout");
            break;
        }
        if (temp_c >= p->preheat_target_c - 2.0f) {
            s_state.phase         = PHASE_SOAK;
            s_state.phase_elapsed_s = 0.0f;
            s_state.soak_hold_s   = 0.0f;
            s_state.setpoint_c    = p->soak_target_c;
            pi_reset(s_pi);
        }
        break;
    }

    /* ---- SOAK ---- */
    case PHASE_SOAK: {
        float duty = pi_step(s_pi, s_state.setpoint_c, temp_c, dt_s);
        hal_ssr_set_duty(duty);
        s_state.power_out = duty;

        if (s_state.phase_elapsed_s >= p->soak_timeout_s) {
            set_fault("Soak timeout");
            break;
        }
        float err = temp_c - p->soak_target_c;
        if (err >= -p->soak_tolerance_c && err <= p->soak_tolerance_c) {
            s_state.soak_hold_s += dt_s;
        } else {
            s_state.soak_hold_s = 0.0f; /* restart hold timer on excursion */
        }
        if (s_state.soak_hold_s >= p->soak_duration_s) {
            s_state.phase         = PHASE_REFLOW;
            s_state.phase_elapsed_s = 0.0f;
            s_state.reflow_hold_s = 0.0f;
            s_state.setpoint_c    = temp_c; /* begin ramp from current temp */
            pi_reset(s_pi);
        }
        break;
    }

    /* ---- REFLOW ---- */
    case PHASE_REFLOW: {
        /* Ramp setpoint toward reflow_target_c */
        float new_sp = s_state.setpoint_c + p->reflow_ramp_c_per_s * dt_s;
        s_state.setpoint_c = (new_sp < p->reflow_target_c) ? new_sp : p->reflow_target_c;

        float duty = pi_step(s_pi, s_state.setpoint_c, temp_c, dt_s);
        hal_ssr_set_duty(duty);
        s_state.power_out = duty;

        if (temp_c > p->reflow_max_c) {
            set_fault("Exceeded max reflow temp");
            break;
        }
        if (s_state.phase_elapsed_s >= p->reflow_timeout_s) {
            set_fault("Reflow timeout");
            break;
        }
        if (temp_c >= p->reflow_liquidus_c)
            s_state.reflow_hold_s += dt_s;

        if (s_state.reflow_hold_s >= p->reflow_hold_s) {
            s_state.phase         = PHASE_COOLING;
            s_state.phase_elapsed_s = 0.0f;
            hal_fan_set_pct(p->cooling_fan_pct);
            hal_ssr_set_duty(0.0f);
            pi_reset(s_pi);
        }
        break;
    }

    /* ---- COOLING ---- */
    case PHASE_COOLING: {
        hal_ssr_set_duty(0.0f);
        s_state.power_out = 0.0f;

        if (s_state.phase_elapsed_s >= p->cooling_timeout_s) {
            set_fault("Cooling timeout");
            break;
        }
        if (temp_c <= p->cooling_exit_c) {
            s_state.phase = PHASE_COMPLETE;
            hal_fan_set_pct(0);
        }
        break;
    }

    default: break;
    }
}

const runner_state_t *runner_get_state(void)         { return &s_state; }
const reflow_profile_t *runner_get_profile(int idx)  { return &g_profiles[idx]; }
