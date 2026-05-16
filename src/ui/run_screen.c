#include "run_screen.h"
#include "../gfx.h"
#include "../profile_runner.h"
#include "../hal.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define GRAPH_X   28
#define GRAPH_Y   60
#define GRAPH_W  284
#define GRAPH_H  140
#define GRAPH_T_MAX_S 240.0f   /* X-axis span: 4 minutes */
#define GRAPH_TEMP_MIN  25.0f
#define GRAPH_TEMP_MAX 280.0f

/* One pixel-column per entry; we scroll when full */
static float s_temp_hist[GRAPH_W];
static float s_sp_hist[GRAPH_W];
static int   s_hist_head = 0;
static bool  s_hist_full = false;

/* Sampling: push a new graph column every ~1 s sim-time */
static float s_sample_accum = 0.0f;
#define SAMPLE_INTERVAL_S (GRAPH_T_MAX_S / GRAPH_W)

extern void app_abort_run(void);

void run_screen_reset(void) {
    memset(s_temp_hist, 0, sizeof(s_temp_hist));
    memset(s_sp_hist,   0, sizeof(s_sp_hist));
    s_hist_head   = 0;
    s_hist_full   = false;
    s_sample_accum = 0.0f;
}

static const char *phase_name(reflow_phase_t p) {
    switch (p) {
        case PHASE_PREHEAT:  return "PREHEAT";
        case PHASE_SOAK:     return "SOAK";
        case PHASE_REFLOW:   return "REFLOW";
        case PHASE_COOLING:  return "COOLING";
        case PHASE_COMPLETE: return "DONE";
        case PHASE_ABORTED:  return "ABORTED";
        case PHASE_FAULT:    return "FAULT";
        default:             return "IDLE";
    }
}

static uint16_t phase_colour(reflow_phase_t p) {
    switch (p) {
        case PHASE_PREHEAT:  return COL_YELLOW;
        case PHASE_SOAK:     return COL_ORANGE;
        case PHASE_REFLOW:   return COL_RED;
        case PHASE_COOLING:  return COL_CYAN;
        case PHASE_COMPLETE: return COL_GREEN;
        default:             return COL_GRAY;
    }
}

void run_screen_draw(const runner_state_t *rs, float tc1_c, float tc2_c,
                     uint32_t elapsed_ms) {
    /* Push sample if enough sim-time has passed */
    float dt_s = elapsed_ms / 1000.0f;
    (void)dt_s; /* elapsed_ms is total, not delta — sampling handled externally */

    gfx_clear(COL_BLACK);

    /* ---- Header bar (y=0..19) ---- */
    gfx_fill_rect(0, 0, GFX_W, 20, COL_DKGRAY);

    uint16_t ph_col = phase_colour(rs->phase);
    char buf[48];
    snprintf(buf, sizeof(buf), "# %s", phase_name(rs->phase));
    gfx_text(6, 6, buf, ph_col, COL_DKGRAY, 1);

    /* Elapsed time */
    int e_s = (int)rs->elapsed_s;
    snprintf(buf, sizeof(buf), "%d:%02d", e_s/60, e_s%60);
    gfx_text_right(GFX_W - 6, 6, buf, COL_WHITE, COL_DKGRAY, 1);

    /* ---- Data row (y=22..43) ---- */
    snprintf(buf, sizeof(buf), "SP%.0f", rs->setpoint_c);
    gfx_text(6, 24, buf, COL_YELLOW, COL_BLACK, 1);

    snprintf(buf, sizeof(buf), "P1:%.1f", tc1_c);
    gfx_text(6 + 6*5 + 4, 24, buf, COL_CYAN, COL_BLACK, 1);

    snprintf(buf, sizeof(buf), "P2:%.1f", tc2_c);
    gfx_text(6 + 6*5 + 4 + 6*8 + 4, 24, buf, COL_LTGRAY, COL_BLACK, 1);

    /* Power bar */
    int bar_x = GFX_W - 70;
    gfx_progress_bar(bar_x, 24, 56, 8, rs->power_out, COL_RED, COL_DKGRAY);
    snprintf(buf, sizeof(buf), "%3d%%", (int)(rs->power_out * 100));
    gfx_text(bar_x + 58, 24, buf, COL_WHITE, COL_BLACK, 1);

    /* ---- Graph area ---- */
    gfx_fill_rect(0, GRAPH_Y - 4, GFX_W, GRAPH_H + 8, COL_DKGRAY);
    gfx_fill_rect(GRAPH_X, GRAPH_Y, GRAPH_W, GRAPH_H, COL_BLACK);
    gfx_rect(GRAPH_X, GRAPH_Y, GRAPH_W, GRAPH_H, COL_GRAY);

    /* Y-axis labels */
    float y_labels[] = {50, 100, 150, 200, 250};
    for (int i = 0; i < 5; i++) {
        snprintf(buf, sizeof(buf), "%d", (int)y_labels[i]);
        float t = (y_labels[i] - GRAPH_TEMP_MIN) / (GRAPH_TEMP_MAX - GRAPH_TEMP_MIN);
        int py = GRAPH_Y + GRAPH_H - 1 - (int)(t * (GRAPH_H - 1));
        gfx_text_right(GRAPH_X - 2, py - 4, buf, COL_LTGRAY, COL_DKGRAY, 1);
        gfx_hline(GRAPH_X, py, GRAPH_W, COL_DKGRAY); /* grid */
    }

    /* Plot temperature history */
    int count = s_hist_full ? GRAPH_W : s_hist_head;
    int start = s_hist_full ? s_hist_head : 0;
    for (int i = 0; i < count; i++) {
        int idx = (start + i) % GRAPH_W;
        gfx_graph_dot(GRAPH_X, GRAPH_Y, GRAPH_W, GRAPH_H,
                      i, s_temp_hist[idx], GRAPH_TEMP_MIN, GRAPH_TEMP_MAX, COL_CYAN);
        /* setpoint dashed (every other pixel) */
        if (i % 2 == 0)
            gfx_graph_dot(GRAPH_X, GRAPH_Y, GRAPH_W, GRAPH_H,
                          i, s_sp_hist[idx], GRAPH_TEMP_MIN, GRAPH_TEMP_MAX, COL_YELLOW);
    }

    /* Current temperature marker */
    float tc_avg = (tc1_c + tc2_c) * 0.5f;
    snprintf(buf, sizeof(buf), "%.0f", tc_avg);
    float t_frac = (tc_avg - GRAPH_TEMP_MIN) / (GRAPH_TEMP_MAX - GRAPH_TEMP_MIN);
    if (t_frac < 0) t_frac = 0;
    else if (t_frac > 1) t_frac = 1;
    int t_py = GRAPH_Y + GRAPH_H - 1 - (int)(t_frac * (GRAPH_H - 1));
    gfx_text(GRAPH_X + GRAPH_W + 2, t_py - 4, buf, COL_CYAN, COL_DKGRAY, 1);

    /* ---- Hint bar ---- */
    gfx_fill_rect(0, GFX_H - 16, GFX_W, 16, COL_DKGRAY);
    gfx_text(4, GFX_H - 12, "[L: --]", COL_LTGRAY, COL_DKGRAY, 1);
    gfx_text_right(GFX_W - 4, GFX_H - 12, "[R Hold: E-STOP]", COL_RED, COL_DKGRAY, 1);
}

/* Push a sample into the history ring buffer. Call at ~1 Hz sim rate. */
void run_screen_push_sample(float temp_c, float setpoint_c) {
    s_temp_hist[s_hist_head] = temp_c;
    s_sp_hist[s_hist_head]   = setpoint_c;
    s_hist_head = (s_hist_head + 1) % GRAPH_W;
    if (s_hist_head == 0) s_hist_full = true;
}

void run_screen_handle(hal_enc_event_t ev) {
    if (ev == ENC_RIGHT_LONG || ev == ENC_BOTH_LONG) {
        app_abort_run();
    }
}
