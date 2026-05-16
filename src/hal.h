#pragma once
#include <stdint.h>
#include <stdbool.h>

/* ---------- display ---------- */
#define DISPLAY_W 320
#define DISPLAY_H 240

/* Push a full RGB565 framebuffer to the display (or SDL window). */
void hal_display_flush(const uint16_t *fb);

/* ---------- temperature sensors ---------- */
typedef struct {
    float    temp_c;
    bool     fault;       /* open/short/gnd fault from MAX31855 */
} hal_tc_reading_t;

void hal_tc_read(hal_tc_reading_t *tc1, hal_tc_reading_t *tc2);

/* ---------- heater SSR ---------- */
/* duty: 0.0–1.0 within the SSR time-proportioning window */
void hal_ssr_set_duty(float duty);

/* ---------- cooling fan ---------- */
/* pct: 0–100 */
void hal_fan_set_pct(uint8_t pct);

/* ---------- buzzer ---------- */
void hal_buzzer_on(uint16_t freq_hz);
void hal_buzzer_off(void);

/* ---------- encoder events ---------- */
typedef enum {
    ENC_NONE = 0,
    ENC_LEFT_CW,
    ENC_LEFT_CCW,
    ENC_LEFT_PRESS,
    ENC_LEFT_LONG,
    ENC_RIGHT_CW,
    ENC_RIGHT_CCW,
    ENC_RIGHT_PRESS,
    ENC_RIGHT_LONG,
    ENC_BOTH_LONG,     /* emergency stop */
} hal_enc_event_t;

/* Returns next encoder event, or ENC_NONE if queue is empty. */
hal_enc_event_t hal_enc_poll(void);

/* ---------- time ---------- */
/* Monotonic milliseconds since boot. */
uint32_t hal_millis(void);

/* ---------- lifecycle ---------- */
/* Called once at startup; backend initialises hardware/SDL/etc. */
void hal_init(void);
/* Called each frame; backend handles SDL events, updates sim state. */
void hal_tick(void);
/* Returns false when the application should exit (SDL window closed, etc.). */
bool hal_running(void);
