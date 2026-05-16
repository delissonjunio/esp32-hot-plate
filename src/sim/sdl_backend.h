#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "../hal.h"

/* Initialise SDL window at display_scale × (320×240).
 * sim_speed_factor controls how many simulated ms advance per real ms. */
void sdl_backend_init(int display_scale, float sim_speed_factor);
void sdl_backend_shutdown(void);

/* Called every loop iteration; processes SDL events, advances sim clock. */
void sdl_backend_tick(void);

bool sdl_backend_running(void);
uint32_t sdl_backend_millis(void);    /* simulated milliseconds */

void sdl_backend_flush(const uint16_t *fb);

hal_enc_event_t sdl_backend_enc_poll(void);

/* Thermal model accessors used by the HAL tc/ssr/fan shims */
void sdl_backend_set_ssr_duty(float duty);
void sdl_backend_set_fan_pct(uint8_t pct);
void sdl_backend_get_tc(float *tc1_c, float *tc2_c);
