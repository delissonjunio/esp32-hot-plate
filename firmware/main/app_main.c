#include "hal.h"
#include "gfx.h"
#include "pi_controller.h"
#include "profile_runner.h"
#include "safety_monitor.h"
#include "sensor_manager.h"
#include "ui/idle_screen.h"
#include "ui/run_screen.h"
#include "ui/config_menu.h"
#include "ui/fault_screen.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "main";

/* ------------------------------------------------------------------ */
/* App state                                                           */
/* ------------------------------------------------------------------ */

typedef enum {
    SCREEN_IDLE = 0,
    SCREEN_RUN,
    SCREEN_CONFIG,
    SCREEN_FAULT,
} app_screen_t;

static app_screen_t    s_screen = SCREEN_IDLE;
static pi_controller_t s_pi;
static char            s_fault_msg[48];

/* ------------------------------------------------------------------ */
/* Screen transition callbacks                                         */
/* ------------------------------------------------------------------ */

void app_start_run(void) {
    safety_reset();
    pi_init(&s_pi, 0.8f, 0.05f);
    runner_start(g_selected_profile);
    run_screen_reset();
    s_screen = SCREEN_RUN;
    ESP_LOGI(TAG, "Run started: %s", runner_get_profile(g_selected_profile)->name);
}

void app_abort_run(void) {
    runner_abort();
    s_screen = SCREEN_IDLE;
    ESP_LOGW(TAG, "Run aborted by user");
}

void app_ack_fault(void) {
    s_screen = SCREEN_IDLE;
    ESP_LOGI(TAG, "Fault acknowledged");
}

void app_open_idle(void)   { s_screen = SCREEN_IDLE; }
void app_open_config(void) { s_screen = SCREEN_CONFIG; }

/* ------------------------------------------------------------------ */
/* Timing                                                              */
/* ------------------------------------------------------------------ */

#define CONTROL_INTERVAL_MS  100u
#define RENDER_INTERVAL_MS    33u
#define GRAPH_SAMPLE_MS     1000u
#define TELEM_INTERVAL_MS    500u

/* ------------------------------------------------------------------ */

void app_main(void) {
    hal_init();
    pi_init(&s_pi, 0.8f, 0.05f);
    runner_init(&s_pi);

    ESP_LOGI(TAG, "Hot plate firmware starting");

    uint32_t last_ctrl   = hal_millis();
    uint32_t last_render = hal_millis();
    uint32_t last_sample = hal_millis();
    uint32_t last_telem  = hal_millis();

    while (hal_running()) {
        hal_tick();

        uint32_t now = hal_millis();

        /* ---- Control loop (100 ms) ---- */
        if (now - last_ctrl >= CONTROL_INTERVAL_MS) {
            float dt_s = (now - last_ctrl) / 1000.0f;
            last_ctrl  = now;

            sensor_reading_t sr;
            sensor_read(&sr);

            if (s_screen == SCREEN_RUN) {
                runner_step(sr.avg_c, dt_s);

                const runner_state_t *rs = runner_get_state();

                safety_result_t safe = safety_check(
                    sr.avg_c, rs->setpoint_c, rs->power_out,
                    sr.tc1_fault, sr.tc2_fault,
                    sr.tc1_c, sr.tc2_c, dt_s);

                if (safe.status >= SAFETY_FAULT_RUNAWAY) {
                    runner_abort();
                    strncpy(s_fault_msg, safe.msg, sizeof(s_fault_msg) - 1);
                    s_screen = SCREEN_FAULT;
                    ESP_LOGE(TAG, "Safety fault: %s", s_fault_msg);
                }

                if (rs->phase == PHASE_FAULT) {
                    strncpy(s_fault_msg, rs->fault_msg, sizeof(s_fault_msg) - 1);
                    s_screen = SCREEN_FAULT;
                    ESP_LOGE(TAG, "Profile fault: %s", s_fault_msg);
                }

                if (rs->phase == PHASE_COMPLETE) {
                    s_screen = SCREEN_IDLE;
                    ESP_LOGI(TAG, "Reflow complete");
                }
                if (rs->phase == PHASE_ABORTED) {
                    s_screen = SCREEN_IDLE;
                }
            }
        }

        /* ---- Graph sample (1 s) ---- */
        if (now - last_sample >= GRAPH_SAMPLE_MS) {
            last_sample = now;
            if (s_screen == SCREEN_RUN) {
                sensor_reading_t sr;
                sensor_read(&sr);
                const runner_state_t *rs = runner_get_state();
                run_screen_push_sample(sr.avg_c, rs->setpoint_c);
            }
        }

        /* ---- UART telemetry (500 ms) ---- */
        if (now - last_telem >= TELEM_INTERVAL_MS) {
            last_telem = now;
            sensor_reading_t sr;
            sensor_read(&sr);
            const runner_state_t *rs = runner_get_state();

            static const char *phase_names[] = {
                "IDLE","PREHEAT","SOAK","REFLOW","COOLING","COMPLETE","ABORTED","FAULT"
            };
            const char *ph = (rs->phase <= PHASE_FAULT) ? phase_names[rs->phase] : "?";

            ESP_LOGI(TAG,
                "phase=%-8s  T1=%5.1f  T2=%5.1f  SP=%5.1f  pwr=%3d%%  t=%us",
                ph,
                sr.tc1_c, sr.tc2_c,
                rs->setpoint_c,
                (int)(rs->power_out * 100),
                (unsigned)rs->elapsed_s);
        }

        /* ---- Render (~30 fps) ---- */
        if (now - last_render >= RENDER_INTERVAL_MS) {
            last_render = now;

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
}
