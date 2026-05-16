#include "fault_screen.h"
#include "../gfx.h"
#include <stdio.h>

extern void app_ack_fault(void);

void fault_screen_draw(const char *fault_msg, float tc1_c, float tc2_c, float power) {
    gfx_clear(COL_BLACK);

    /* ---- Hatched fault header ---- */
    gfx_fill_rect(0, 0, GFX_W, 28, COL_RED);
    for (int x = 0; x < GFX_W; x += 6)
        gfx_vline(x, 0, 28, COL_ORANGE);
    gfx_text_center(GFX_W/2, 10, "!! FAULT !!", COL_WHITE, COL_RED, 1);

    /* ---- Fault message ---- */
    gfx_text_center(GFX_W/2, 42, "SAFETY FAULT", COL_RED, COL_BLACK, 2);
    gfx_text_center(GFX_W/2, 70, fault_msg, COL_YELLOW, COL_BLACK, 1);

    /* ---- Heater forced off ---- */
    gfx_text_center(GFX_W/2, 90, "HEATER DISABLED", COL_RED, COL_BLACK, 1);

    /* ---- Separator ---- */
    gfx_hline(20, 105, GFX_W - 40, COL_GRAY);

    /* ---- Live sensor readings ---- */
    char buf[32];
    snprintf(buf, sizeof(buf), "Probe 1: %.1f\xB0""C", tc1_c);
    gfx_text(20, 115, buf, COL_CYAN, COL_BLACK, 1);

    snprintf(buf, sizeof(buf), "Probe 2: %.1f\xB0""C", tc2_c);
    gfx_text(20, 128, buf, COL_LTGRAY, COL_BLACK, 1);

    snprintf(buf, sizeof(buf), "PWR: %.0f%%", power * 100.0f);
    gfx_text(20, 141, buf, COL_GRAY, COL_BLACK, 1);

    /* ---- Instructions ---- */
    gfx_text_center(GFX_W/2, 165, "Press RIGHT to acknowledge", COL_WHITE, COL_BLACK, 1);
    gfx_text_center(GFX_W/2, 178, "and return to IDLE.", COL_WHITE, COL_BLACK, 1);

    /* ---- Hint bar ---- */
    gfx_fill_rect(0, GFX_H - 16, GFX_W, 16, COL_DKGRAY);
    gfx_text_center(GFX_W/2, GFX_H - 12, "[R: Acknowledge]", COL_YELLOW, COL_DKGRAY, 1);
}

void fault_screen_handle(hal_enc_event_t ev) {
    if (ev == ENC_RIGHT_PRESS) {
        app_ack_fault();
    }
}
