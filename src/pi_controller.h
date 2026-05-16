#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    float kp;
    float ki;
    float integral;
    float output;        /* last computed output, 0–1 */
} pi_controller_t;

void  pi_init(pi_controller_t *c, float kp, float ki);
void  pi_reset(pi_controller_t *c);
float pi_step(pi_controller_t *c, float setpoint, float measured, float dt_s);
