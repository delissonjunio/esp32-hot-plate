#include "idle_screen.h"
#include "../gfx.h"
#include "../profile_runner.h"
#include "../hal.h"
#include <stdio.h>
#include <string.h>

/* App state — transitions to run managed by main */
extern int  g_selected_profile;
extern void app_start_run(void);
extern void app_open_config(void);

void idle_screen_draw(float tc1_c, float tc2_c, int selected_profile, int profile_count) {
    gfx_clear(COL_BLACK);

    /* ---- Header ---- */
    gfx_fill_rect(0, 0, GFX_W, 18, COL_DKGRAY);
    gfx_text_center(GFX_W/2, 5, "ESP32 HOT PLATE", COL_WHITE, COL_DKGRAY, 1);

    /* ---- Live temperatures ---- */
    char buf[32];
    gfx_text(8, 26, "Probe 1:", COL_LTGRAY, COL_BLACK, 1);
    snprintf(buf, sizeof(buf), "%.1f\xB0""C", tc1_c);
    gfx_text(8 + 6*8 + 2, 26, buf, COL_CYAN, COL_BLACK, 1);

    gfx_text(GFX_W/2 + 8, 26, "Probe 2:", COL_LTGRAY, COL_BLACK, 1);
    snprintf(buf, sizeof(buf), "%.1f\xB0""C", tc2_c);
    gfx_text(GFX_W/2 + 8 + 6*8 + 2, 26, buf, COL_CYAN, COL_BLACK, 1);

    /* ---- Separator ---- */
    gfx_hline(0, 40, GFX_W, COL_GRAY);

    /* ---- Profile selector ---- */
    gfx_text(8, 52, "Profile:", COL_LTGRAY, COL_BLACK, 1);

    /* Left / right arrows */
    gfx_text(8, 68, "<", selected_profile > 0 ? COL_WHITE : COL_GRAY, COL_BLACK, 2);

    const reflow_profile_t *prof = runner_get_profile(selected_profile);
    gfx_text_center(GFX_W/2, 70, prof->name, COL_YELLOW, COL_BLACK, 2);

    gfx_text_right(GFX_W - 8, 68, ">",
        selected_profile < profile_count-1 ? COL_WHITE : COL_GRAY, COL_BLACK, 2);

    /* Profile key parameters */
    snprintf(buf, sizeof(buf), "Peak %.0f\xB0""C  Soak %ds",
             prof->phase.reflow_target_c, prof->phase.soak_duration_s);
    gfx_text_center(GFX_W/2, 94, buf, COL_LTGRAY, COL_BLACK, 1);

    /* ---- Separator ---- */
    gfx_hline(0, 110, GFX_W, COL_GRAY);

    /* ---- Buttons ---- */
    /* START */
    gfx_fill_rect(20, 122, 120, 36, COL_GREEN);
    gfx_rect(20, 122, 120, 36, COL_WHITE);
    gfx_text_center(80, 135, "> START", COL_BLACK, COL_GREEN, 1);

    /* CONFIG */
    gfx_fill_rect(180, 122, 120, 36, COL_DKGRAY);
    gfx_rect(180, 122, 120, 36, COL_LTGRAY);
    gfx_text_center(240, 135, "# CONFIG", COL_WHITE, COL_DKGRAY, 1);

    /* ---- Hint bar ---- */
    gfx_fill_rect(0, GFX_H - 16, GFX_W, 16, COL_DKGRAY);
    gfx_text(4, GFX_H - 12, "[L:Profile]", COL_LTGRAY, COL_DKGRAY, 1);
    gfx_text_right(GFX_W - 4, GFX_H - 12, "[R:Select]", COL_LTGRAY, COL_DKGRAY, 1);
}

void idle_screen_handle(hal_enc_event_t ev) {
    switch (ev) {
        case ENC_LEFT_CW:
            if (g_selected_profile < g_profile_count - 1)
                g_selected_profile++;
            break;
        case ENC_LEFT_CCW:
            if (g_selected_profile > 0)
                g_selected_profile--;
            break;
        case ENC_RIGHT_PRESS:
        case ENC_RIGHT_CW:
            app_start_run();
            break;
        case ENC_LEFT_PRESS:
            app_open_config();
            break;
        default: break;
    }
}
