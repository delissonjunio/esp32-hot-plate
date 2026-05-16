#pragma once
#include <stdbool.h>

typedef enum {
    SAFETY_OK = 0,
    SAFETY_WARN_SENSOR_DIVERGE,
    SAFETY_FAULT_RUNAWAY,
    SAFETY_FAULT_OVERSHOOT,
    SAFETY_FAULT_MAX_TEMP,
    SAFETY_FAULT_SENSOR_FAIL,
    SAFETY_FAULT_SENSOR_DIVERGE,
} safety_status_t;

typedef struct {
    safety_status_t status;
    char            msg[48];
} safety_result_t;

/* Call every control tick.
 * temp_c        : averaged plate temperature
 * setpoint_c    : current PI setpoint
 * ssr_duty      : current heater duty (0–1)
 * tc1_fault     : MAX31855 fault flag
 * tc2_fault     : MAX31855 fault flag
 * dt_s          : seconds since last call
 */
safety_result_t safety_check(float temp_c, float setpoint_c, float ssr_duty,
                              bool tc1_fault, bool tc2_fault,
                              float tc1_c, float tc2_c,
                              float dt_s);

void safety_reset(void);
