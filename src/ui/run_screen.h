#pragma once
#include "../hal.h"
#include "../profile_runner.h"

/* Call once per render tick. */
void run_screen_draw(const runner_state_t *rs, float tc1_c, float tc2_c,
                     uint32_t elapsed_ms);

void run_screen_handle(hal_enc_event_t ev);

/* Reset graph buffer when a new run starts. */
void run_screen_reset(void);

/* Push a temperature/setpoint sample into the graph history (~1 Hz). */
void run_screen_push_sample(float temp_c, float setpoint_c);
