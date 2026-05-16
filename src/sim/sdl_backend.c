#include "sdl_backend.h"
#include "thermal_model.h"
#include <SDL2/SDL.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* Internal state                                                       */
/* ------------------------------------------------------------------ */

static SDL_Window   *s_window   = NULL;
static SDL_Renderer *s_renderer = NULL;
static SDL_Texture  *s_texture  = NULL;  /* RGB565 streaming texture */

static int     s_scale       = 1;
static float   s_speed       = 1.0f;
static bool    s_running     = true;

/* Persisted window position */
static char s_pos_path[1024] = "";

/* Simulated clock (ms) */
static uint32_t s_sim_ms     = 0;
static uint32_t s_last_real  = 0;

/* Thermal model */
static thermal_model_t s_thermal;
static float   s_ssr_duty   = 0.0f;
static uint8_t s_fan_pct    = 0;

/* Encoder event ring buffer (small) */
#define ENC_BUF 16
static hal_enc_event_t s_enc_buf[ENC_BUF];
static int s_enc_head = 0, s_enc_tail = 0;

static void enc_push(hal_enc_event_t e) {
    int next = (s_enc_head + 1) % ENC_BUF;
    if (next != s_enc_tail) {
        s_enc_buf[s_enc_head] = e;
        s_enc_head = next;
    }
}

/* ------------------------------------------------------------------ */

static void load_window_pos(int *x, int *y) {
    *x = SDL_WINDOWPOS_CENTERED;
    *y = SDL_WINDOWPOS_CENTERED;
    if (s_pos_path[0] == '\0') return;
    FILE *f = fopen(s_pos_path, "r");
    if (!f) return;
    int rx, ry;
    if (fscanf(f, "%d %d", &rx, &ry) == 2 && ry >= 0)
        *x = rx, *y = ry;
    fclose(f);
}

static void save_window_pos(void) {
    if (!s_window || s_pos_path[0] == '\0') return;
    int x, y;
    SDL_GetWindowPosition(s_window, &x, &y);
    FILE *f = fopen(s_pos_path, "w");
    if (!f) return;
    fprintf(f, "%d %d\n", x, y);
    fclose(f);
}

/* ------------------------------------------------------------------ */

void sdl_backend_init(int display_scale, float sim_speed_factor) {
    s_scale = display_scale;
    s_speed = sim_speed_factor;

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        SDL_Quit();
        return;
    }

    char *pref = SDL_GetPrefPath("hot-plate", "hot_plate_sim");
    if (pref) {
        snprintf(s_pos_path, sizeof(s_pos_path), "%swindow_pos.txt", pref);
        SDL_free(pref);
    }

    int win_w = DISPLAY_W * s_scale;
    int win_h = DISPLAY_H * s_scale;
    int win_x, win_y;
    load_window_pos(&win_x, &win_y);

    s_window = SDL_CreateWindow(
        "ESP32 Hot Plate Sim",
        win_x, win_y,
        win_w, win_h, 0);
    if (!s_window) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        SDL_Quit();
        return;
    }

    s_renderer = SDL_CreateRenderer(s_window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!s_renderer) {
        s_renderer = SDL_CreateRenderer(s_window, -1, 0);
    }

    /* RGB565 texture — matches hardware framebuffer format exactly */
    s_texture = SDL_CreateTexture(s_renderer,
        SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING,
        DISPLAY_W, DISPLAY_H);
    if (!s_texture) {
        fprintf(stderr, "SDL_CreateTexture: %s\n", SDL_GetError());
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); /* nearest-neighbour */

    thermal_model_init(&s_thermal);
    s_last_real = SDL_GetTicks();
}

void sdl_backend_shutdown(void) {
    save_window_pos();
    if (s_texture)  SDL_DestroyTexture(s_texture);
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    if (s_window)   SDL_DestroyWindow(s_window);
    SDL_Quit();
}

/* ------------------------------------------------------------------ */
/* Key → encoder event mapping                                         */
/*                                                                     */
/*  Left encoder:    A/D = CW/CCW,  F = press,  G = long-press        */
/*  Right encoder:   Left/Right arrows = CW/CCW, Up = press, Down = long */
/*  Both-long:       Escape                                            */
/* ------------------------------------------------------------------ */
static void handle_keydown(SDL_Keycode k) {
    switch (k) {
        case SDLK_a:      enc_push(ENC_LEFT_CCW);   break;
        case SDLK_d:      enc_push(ENC_LEFT_CW);    break;
        case SDLK_f:      enc_push(ENC_LEFT_PRESS); break;
        case SDLK_g:      enc_push(ENC_LEFT_LONG);  break;

        case SDLK_LEFT:   enc_push(ENC_RIGHT_CCW);  break;
        case SDLK_RIGHT:  enc_push(ENC_RIGHT_CW);   break;
        case SDLK_UP:     enc_push(ENC_RIGHT_PRESS);break;
        case SDLK_DOWN:   enc_push(ENC_RIGHT_LONG); break;

        case SDLK_ESCAPE: enc_push(ENC_BOTH_LONG);  break;
        default: break;
    }
}

void sdl_backend_tick(void) {
    /* Advance simulated clock */
    uint32_t real_now = SDL_GetTicks();
    uint32_t real_dt  = real_now - s_last_real;
    s_last_real = real_now;

    float sim_dt_s = (real_dt / 1000.0f) * s_speed;
    s_sim_ms += (uint32_t)(real_dt * s_speed);

    thermal_model_step(&s_thermal, sim_dt_s, s_ssr_duty, s_fan_pct);

    /* SDL events */
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                s_running = false;
                break;
            case SDL_KEYDOWN:
                handle_keydown(ev.key.keysym.sym);
                break;
        }
    }
}

bool sdl_backend_running(void)   { return s_running; }
uint32_t sdl_backend_millis(void){ return s_sim_ms; }

void sdl_backend_flush(const uint16_t *fb) {
    SDL_UpdateTexture(s_texture, NULL, fb, DISPLAY_W * sizeof(uint16_t));
    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, NULL, NULL);
    SDL_RenderPresent(s_renderer);
}

hal_enc_event_t sdl_backend_enc_poll(void) {
    if (s_enc_head == s_enc_tail) return ENC_NONE;
    hal_enc_event_t e = s_enc_buf[s_enc_tail];
    s_enc_tail = (s_enc_tail + 1) % ENC_BUF;
    return e;
}

void sdl_backend_set_ssr_duty(float duty) { s_ssr_duty = duty; }
void sdl_backend_set_fan_pct(uint8_t pct) { s_fan_pct  = pct;  }
void sdl_backend_get_tc(float *tc1_c, float *tc2_c) {
    *tc1_c = s_thermal.tc1_c;
    *tc2_c = s_thermal.tc2_c;
}
