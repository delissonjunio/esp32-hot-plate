#include "../hal.h"
#include "../gfx.h"
#include "sdl_backend.h"
#include "../pi_controller.h"
#include "../profile_runner.h"
#include "../safety_monitor.h"
#include "../sensor_manager.h"
#include "../ui/idle_screen.h"
#include "../ui/run_screen.h"
#include "../ui/config_menu.h"
#include "../ui/fault_screen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Globals read by hal_sim.c and UI screens                            */
/* ------------------------------------------------------------------ */

int   g_display_scale = 2;
float g_sim_speed     = 5.0f;   /* 5× real-time by default */

/* ------------------------------------------------------------------ */
/* Application screen state                                            */
/* ------------------------------------------------------------------ */

typedef enum {
    SCREEN_IDLE = 0,
    SCREEN_RUN,
    SCREEN_CONFIG,
    SCREEN_FAULT,
} app_screen_t;

static app_screen_t s_screen = SCREEN_IDLE;
static pi_controller_t s_pi;

/* Fault message saved when a fault transitions us away from SCREEN_RUN */
static char s_fault_msg[48];

/* ------------------------------------------------------------------ */
/* Screen transition callbacks (called from UI modules)               */
/* ------------------------------------------------------------------ */

void app_start_run(void) {
    sensor_reading_t sr;
    sensor_read(&sr);
    safety_reset();
    pi_init(&s_pi, 0.8f, 0.05f);
    runner_start(g_selected_profile, sr.avg_c);
    run_screen_reset();
    s_screen = SCREEN_RUN;
}

void app_abort_run(void) {
    runner_abort();
    s_screen = SCREEN_IDLE;
}

void app_ack_fault(void) {
    s_screen = SCREEN_IDLE;
}

void app_open_idle(void) {
    s_screen = SCREEN_IDLE;
}

void app_open_config(void) {
    s_screen = SCREEN_CONFIG;
}

/* ------------------------------------------------------------------ */
/* Control-loop timing                                                 */
/* ------------------------------------------------------------------ */

#define CONTROL_INTERVAL_MS  100u
#define RENDER_INTERVAL_MS    33u   /* ~30 fps */
#define GRAPH_SAMPLE_MS     1000u

static uint32_t s_last_ctrl_ms   = 0;
static uint32_t s_last_render_ms = 0;
static uint32_t s_last_sample_ms = 0;

char KEYBOARD_MAPPING[] = \
   "  A / D        Left encoder CCW / CW\n"
   "  F            Left encoder press\n"
   "  G            Left encoder long-press\n"
   "  Left / Right Right encoder CCW / CW\n"
   "  Up           Right encoder press\n"
   "  Down         Right encoder long-press\n"
   "  Escape       Both encoders long (E-STOP)\n";

/* ------------------------------------------------------------------ */

static void parse_args(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--speed=", 8) == 0)
            g_sim_speed = (float)atof(argv[i] + 8);
        else if (strncmp(argv[i], "--scale=", 8) == 0)
            g_display_scale = atoi(argv[i] + 8);
        else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: hot_plate_sim [--speed=N] [--scale=1|2]\n"
                   "  --speed=N   simulation speed multiplier (default 5)\n"
                   "  --scale=N   display pixel scale 1 or 2 (default 2)\n"
                   "\nKeyboard mapping:\n"
                   );
            printf("%s", KEYBOARD_MAPPING);
            exit(0);
        }
    }
    printf("Keyboard mapping:\n");
    printf("%s", KEYBOARD_MAPPING);
    if (g_display_scale < 1) g_display_scale = 1;
    if (g_display_scale > 4) g_display_scale = 4;
}

int main(int argc, char **argv) {
    parse_args(argc, argv);

    hal_init();
    pi_init(&s_pi, 0.8f, 0.05f);
    runner_init(&s_pi);

    printf("Hot plate sim started  speed=%.1fx  scale=%dx\n",
           g_sim_speed, g_display_scale);

    s_last_ctrl_ms   = hal_millis();
    s_last_render_ms = hal_millis();
    s_last_sample_ms = hal_millis();

    while (hal_running()) {
        hal_tick();   /* advance sim clock, poll SDL events */

        uint32_t now = hal_millis();

        /* ---- Control loop (every 100 ms sim-time) ---- */
        if (now - s_last_ctrl_ms >= CONTROL_INTERVAL_MS) {
            const float dt_s = (now - s_last_ctrl_ms) / 1000.0f;
            s_last_ctrl_ms = now;

            sensor_reading_t sr;
            sensor_read(&sr);

            if (s_screen == SCREEN_RUN) {
                runner_step(sr.avg_c, dt_s);

                const runner_state_t *rs = runner_get_state();

                /* Safety check */
                safety_result_t safe = safety_check(
                    sr.avg_c, rs->setpoint_c, rs->power_out,
                    sr.tc1_fault, sr.tc2_fault,
                    sr.tc1_c, sr.tc2_c, dt_s);

                if (safe.status >= SAFETY_FAULT_RUNAWAY) {
                    runner_abort();
                    strncpy(s_fault_msg, safe.msg, sizeof(s_fault_msg)-1);
                    s_screen = SCREEN_FAULT;
                }

                if (rs->phase == PHASE_FAULT) {
                    strncpy(s_fault_msg, rs->fault_msg, sizeof(s_fault_msg)-1);
                    s_screen = SCREEN_FAULT;
                }

                if (rs->phase == PHASE_COMPLETE || rs->phase == PHASE_ABORTED)
                    s_screen = SCREEN_IDLE;
            }
        }

        /* ---- Graph sample (every 1 s sim-time) ---- */
        if (now - s_last_sample_ms >= GRAPH_SAMPLE_MS) {
            s_last_sample_ms = now;
            if (s_screen == SCREEN_RUN) {
                sensor_reading_t sr;
                sensor_read(&sr);
                const runner_state_t *rs = runner_get_state();
                run_screen_push_sample(sr.avg_c, rs->setpoint_c);
            }
        }

        /* ---- Render (~30 fps) ---- */
        if (now - s_last_render_ms >= RENDER_INTERVAL_MS) {
            s_last_render_ms = now;

            sensor_reading_t sr;
            sensor_read(&sr);

            hal_enc_event_t ev = hal_enc_poll();

            switch (s_screen) {
                case SCREEN_IDLE:
                    if (ev != ENC_NONE) idle_screen_handle(ev);
                    idle_screen_draw(sr.tc1_c, sr.tc2_c,
                                     g_selected_profile, g_profile_count);
                    break;
                case SCREEN_RUN: {
                    if (ev != ENC_NONE) run_screen_handle(ev);
                    const runner_state_t *rs = runner_get_state();
                    run_screen_draw(rs, sr.tc1_c, sr.tc2_c, now);
                    break;
                }
                case SCREEN_CONFIG:
                    if (ev != ENC_NONE) config_menu_handle(ev);
                    config_menu_draw();
                    break;
                case SCREEN_FAULT:
                    if (ev != ENC_NONE) fault_screen_handle(ev);
                    fault_screen_draw(s_fault_msg, sr.tc1_c, sr.tc2_c, 0.0f);
                    break;
            }

            hal_display_flush(gfx_fb);
        }
    }

    sdl_backend_shutdown();
    return 0;
}
