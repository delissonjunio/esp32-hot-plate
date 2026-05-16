#include "safety_monitor.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

#define MAX_PLATE_C          280.0f
#define RUNAWAY_RATE_C_S     10.0f
#define OVERSHOOT_MARGIN_C   15.0f
#define OVERSHOOT_TIMEOUT_S   5.0f
#define SENSOR_WARN_C        10.0f
#define SENSOR_FAULT_C       20.0f

static float s_prev_temp    = 0.0f;
static float s_overshoot_t  = 0.0f;
static bool  s_initialized  = false;

void safety_reset(void) {
    s_prev_temp   = 0.0f;
    s_overshoot_t = 0.0f;
    s_initialized = false;
}

safety_result_t safety_check(float temp_c, float setpoint_c, float ssr_duty,
                              bool tc1_fault, bool tc2_fault,
                              float tc1_c, float tc2_c,
                              float dt_s) {
    safety_result_t r = { SAFETY_OK, "" };
    (void)ssr_duty;

    if (tc1_fault && tc2_fault) {
        r.status = SAFETY_FAULT_SENSOR_FAIL;
        snprintf(r.msg, sizeof(r.msg), "Both TC sensors failed");
        return r;
    }

    if (temp_c > MAX_PLATE_C) {
        r.status = SAFETY_FAULT_MAX_TEMP;
        snprintf(r.msg, sizeof(r.msg), "Plate %.0f°C > max %.0f°C", temp_c, MAX_PLATE_C);
        return r;
    }

    /* Rate-of-rise runaway detection */
    if (s_initialized && dt_s > 0.0f) {
        float rate = (temp_c - s_prev_temp) / dt_s;
        if (rate > RUNAWAY_RATE_C_S) {
            r.status = SAFETY_FAULT_RUNAWAY;
            snprintf(r.msg, sizeof(r.msg), "Runaway: %.1f°C/s", rate);
            return r;
        }
    }
    s_prev_temp   = temp_c;
    s_initialized = true;

    /* Sustained overshoot detection */
    if (temp_c > setpoint_c + OVERSHOOT_MARGIN_C) {
        s_overshoot_t += dt_s;
        if (s_overshoot_t >= OVERSHOOT_TIMEOUT_S) {
            r.status = SAFETY_FAULT_OVERSHOOT;
            snprintf(r.msg, sizeof(r.msg),
                     "Overshoot %.0f > SP+%.0f for %.0fs",
                     temp_c, OVERSHOOT_MARGIN_C, OVERSHOOT_TIMEOUT_S);
            return r;
        }
    } else {
        s_overshoot_t = 0.0f;
    }

    /* Sensor divergence */
    if (!tc1_fault && !tc2_fault) {
        float diff = fabsf(tc1_c - tc2_c);
        if (diff > SENSOR_FAULT_C) {
            r.status = SAFETY_FAULT_SENSOR_DIVERGE;
            snprintf(r.msg, sizeof(r.msg), "TC diverge %.1f°C", diff);
            return r;
        }
        if (diff > SENSOR_WARN_C) {
            r.status = SAFETY_WARN_SENSOR_DIVERGE;
            snprintf(r.msg, sizeof(r.msg), "TC warn %.1f°C", diff);
        }
    }

    return r;
}
