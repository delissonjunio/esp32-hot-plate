#include "pi_controller.h"

void pi_init(pi_controller_t *c, float kp, float ki) {
    c->kp = kp;
    c->ki = ki;
    c->integral = 0.0f;
    c->output   = 0.0f;
}

void pi_reset(pi_controller_t *c) {
    c->integral = 0.0f;
    c->output   = 0.0f;
}

float pi_step(pi_controller_t *c, float setpoint, float measured, float dt_s) {
    float error  = setpoint - measured;
    float output = c->kp * error + c->ki * c->integral;

    /* Anti-windup: only integrate when output is not saturated */
    bool at_max = (output >= 1.0f && error > 0.0f);
    bool at_min = (output <= 0.0f && error < 0.0f);
    if (!at_max && !at_min)
        c->integral += error * dt_s;

    if (output > 1.0f) output = 1.0f;
    if (output < 0.0f) output = 0.0f;
    c->output = output;
    return output;
}
