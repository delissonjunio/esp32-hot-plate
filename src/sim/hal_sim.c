/* Desktop HAL implementation — delegates to sdl_backend. */
#include "../hal.h"
#include "sdl_backend.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

/* Populated by main() before hal_init() */
extern int   g_display_scale;
extern float g_sim_speed;

void hal_init(void)  { sdl_backend_init(g_display_scale, g_sim_speed); }
void hal_tick(void)  { sdl_backend_tick(); }
bool hal_running(void) { return sdl_backend_running(); }
uint32_t hal_millis(void) { return sdl_backend_millis(); }

void hal_display_flush(const uint16_t *fb) { sdl_backend_flush(fb); }

void hal_tc_read(hal_tc_reading_t *tc1, hal_tc_reading_t *tc2) {
    float c1, c2;
    sdl_backend_get_tc(&c1, &c2);
    tc1->temp_c = c1;  tc1->fault = false;
    tc2->temp_c = c2;  tc2->fault = false;
}

void hal_ssr_set_duty(float duty) { sdl_backend_set_ssr_duty(duty); }
void hal_fan_set_pct(uint8_t pct) { sdl_backend_set_fan_pct(pct); }

void hal_buzzer_on(uint16_t freq_hz)  { (void)freq_hz; /* no audio in sim */ }
void hal_buzzer_off(void) {}

hal_enc_event_t hal_enc_poll(void) { return sdl_backend_enc_poll(); }
