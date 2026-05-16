#include "config_menu.h"
#include "../gfx.h"
#include "../profile_runner.h"
#include <stdio.h>

extern void app_open_idle(void);

static int s_cursor = 0;

static const char *s_items[] = {
    "PI Kp",
    "PI Ki",
    "SSR Window (ms)",
    "Back",
};
#define ITEM_COUNT 4

void config_menu_draw(void) {
    gfx_clear(COL_BLACK);

    gfx_fill_rect(0, 0, GFX_W, 18, COL_DKGRAY);
    gfx_text_center(GFX_W/2, 5, "CONFIGURATION", COL_WHITE, COL_DKGRAY, 1);

    for (int i = 0; i < ITEM_COUNT; i++) {
        int y = 28 + i * 20;
        bool sel = (i == s_cursor);
        if (sel) gfx_fill_rect(0, y - 2, GFX_W, 18, COL_DKGRAY);
        gfx_text(16, y, s_items[i], sel ? COL_YELLOW : COL_WHITE, sel ? COL_DKGRAY : COL_BLACK, 1);
        if (sel) gfx_text(4, y, ">", COL_YELLOW, COL_DKGRAY, 1);
    }

    gfx_fill_rect(0, GFX_H - 16, GFX_W, 16, COL_DKGRAY);
    gfx_text(4, GFX_H - 12, "[L:Nav]", COL_LTGRAY, COL_DKGRAY, 1);
    gfx_text_right(GFX_W - 4, GFX_H - 12, "[R:Select]", COL_LTGRAY, COL_DKGRAY, 1);
}

void config_menu_handle(hal_enc_event_t ev) {
    switch (ev) {
        case ENC_LEFT_CW:
            if (s_cursor < ITEM_COUNT - 1) s_cursor++;
            break;
        case ENC_LEFT_CCW:
            if (s_cursor > 0) s_cursor--;
            break;
        case ENC_RIGHT_PRESS:
            if (s_cursor == ITEM_COUNT - 1) /* Back */
                app_open_idle();
            break;
        case ENC_LEFT_LONG:
            app_open_idle();
            break;
        default: break;
    }
}
