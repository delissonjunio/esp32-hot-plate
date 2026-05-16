#include "hal.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "hal";

/* ------------------------------------------------------------------ */
/* Pin assignments (from WIKI pinout table)                            */
/* ------------------------------------------------------------------ */
#define SPI_MOSI     6
#define SPI_MISO     5
#define SPI_SCLK     4
#define TC1_CS       7
#define TC2_CS      10
#define DISP_CS     20
#define DISP_DC     21
#define DISP_RST     1
#define DISP_BL      0
#define SSR_GPIO     3
#define FAN_GPIO    11
#define BUZZER_GPIO 12
#define ENC_A_CLK   13
#define ENC_A_DT    14
#define ENC_A_SW    15
#define ENC_B_CLK   16
#define ENC_B_DT    17
#define ENC_B_SW    18

/* ------------------------------------------------------------------ */
/* ================================================================== */
/*  STUB MODE — thermal model replaces real SPI sensors/actuators     */
/* ================================================================== */
/* ------------------------------------------------------------------ */
#ifdef CONFIG_HOTPLATE_STUB_SENSORS

#include "sim/thermal_model.h"
#include "driver/uart.h"

static thermal_model_t s_thermal;
static float           s_ssr_duty  = 0.0f;
static uint8_t         s_fan_pct   = 0;
static int64_t         s_last_us   = 0;
static QueueHandle_t   s_enc_queue;

/* Maps UART keypresses to encoder events (same layout as the SDL sim). */
static void uart_key_task(void *arg) {
    (void)arg;
    uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
    ESP_LOGI(TAG, "QEMU keys: a/d=left CCW/CW  f=left press  g=left long"
                  "  j/l=right CCW/CW  k=right press  m=right long  ESC=e-stop");
    uint8_t ch;
    for (;;) {
        if (uart_read_bytes(UART_NUM_0, &ch, 1, portMAX_DELAY) <= 0) continue;
        hal_enc_event_t ev = ENC_NONE;
        switch (ch) {
            case 'a':   ev = ENC_LEFT_CCW;    break;
            case 'd':   ev = ENC_LEFT_CW;     break;
            case 'f':   ev = ENC_LEFT_PRESS;  break;
            case 'g':   ev = ENC_LEFT_LONG;   break;
            case 'j':   ev = ENC_RIGHT_CCW;   break;
            case 'l':   ev = ENC_RIGHT_CW;    break;
            case 'k':   ev = ENC_RIGHT_PRESS; break;
            case 'm':   ev = ENC_RIGHT_LONG;  break;
            case 0x1b:  ev = ENC_BOTH_LONG;   break;
            default: break;
        }
        if (ev != ENC_NONE) xQueueSend(s_enc_queue, &ev, 0);
    }
}

void hal_init(void) {
    thermal_model_init(&s_thermal);
    s_last_us   = esp_timer_get_time();
    s_enc_queue = xQueueCreate(8, sizeof(hal_enc_event_t));
    xTaskCreate(uart_key_task, "uart_key", 2048, NULL, 5, NULL);
    ESP_LOGI(TAG, "HAL init (stub sensors)");
}

void hal_tick(void) {
    int64_t now  = esp_timer_get_time();
    float   dt_s = (now - s_last_us) * 1e-6f;
    s_last_us    = now;
    thermal_model_step(&s_thermal, dt_s, s_ssr_duty, s_fan_pct);
    vTaskDelay(1); /* yield scheduler */
}

bool     hal_running(void)    { return true; }
uint32_t hal_millis(void)     { return (uint32_t)(esp_timer_get_time() / 1000); }

void hal_display_flush(const uint16_t *fb) { (void)fb; /* no display in stub */ }

void hal_tc_read(hal_tc_reading_t *tc1, hal_tc_reading_t *tc2) {
    tc1->temp_c = s_thermal.tc1_c;  tc1->fault = false;
    tc2->temp_c = s_thermal.tc2_c;  tc2->fault = false;
}

void hal_ssr_set_duty(float duty) { s_ssr_duty = duty; }
void hal_fan_set_pct(uint8_t pct) { s_fan_pct  = pct;  }

void hal_buzzer_on(uint16_t freq_hz)  { (void)freq_hz; }
void hal_buzzer_off(void) {}

hal_enc_event_t hal_enc_poll(void) {
    hal_enc_event_t ev = ENC_NONE;
    xQueueReceive(s_enc_queue, &ev, 0);
    return ev;
}

#else /* ============================================================ */
/*  HARDWARE MODE — real ESP-IDF peripheral drivers                   */
/* =================================================================  */

/* ------------------------------------------------------------------ */
/* SPI handles                                                         */
/* ------------------------------------------------------------------ */
static spi_device_handle_t s_disp_spi;
static spi_device_handle_t s_tc1_spi;
static spi_device_handle_t s_tc2_spi;

/* ------------------------------------------------------------------ */
/* SSR time-proportioning state (managed in hal_tick)                 */
/* ------------------------------------------------------------------ */
#define SSR_WINDOW_MS 2000
static float    s_ssr_duty    = 0.0f;
static uint32_t s_ssr_win_start = 0;

/* ------------------------------------------------------------------ */
/* LEDC channels                                                       */
/* ------------------------------------------------------------------ */
#define LEDC_SPEED      LEDC_LOW_SPEED_MODE
#define FAN_CHANNEL     LEDC_CHANNEL_0
#define BUZZER_CHANNEL  LEDC_CHANNEL_1
#define FAN_TIMER       LEDC_TIMER_0
#define BUZZER_TIMER    LEDC_TIMER_1

/* ------------------------------------------------------------------ */
/* Encoder event queue                                                 */
/* ------------------------------------------------------------------ */
static QueueHandle_t s_enc_queue;

typedef struct { uint8_t pin; uint8_t level; } enc_isr_event_t;

static void IRAM_ATTR enc_isr(void *arg) {
    uint32_t pin = (uint32_t)(uintptr_t)arg;
    enc_isr_event_t ev = { .pin = (uint8_t)pin, .level = (uint8_t)gpio_get_level(pin) };
    xQueueSendFromISR(s_enc_queue, &ev, NULL);
}

/* ------------------------------------------------------------------ */
/* ST7789VW display helpers                                            */
/* ------------------------------------------------------------------ */
static void disp_cmd(uint8_t cmd) {
    gpio_set_level(DISP_DC, 0);
    spi_transaction_t t = { .length = 8, .tx_data = {cmd}, .flags = SPI_TRANS_USE_TXDATA };
    spi_device_polling_transmit(s_disp_spi, &t);
}

static void disp_data(const uint8_t *data, size_t len) {
    if (!len) return;
    gpio_set_level(DISP_DC, 1);
    spi_transaction_t t = { .length = len * 8, .tx_buffer = data };
    spi_device_polling_transmit(s_disp_spi, &t);
}

static void disp_data_u8(uint8_t b) { disp_data(&b, 1); }

static void st7789_init(void) {
    /* Hardware reset */
    gpio_set_level(DISP_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(DISP_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    disp_cmd(0x01);  /* SWRESET */
    vTaskDelay(pdMS_TO_TICKS(150));
    disp_cmd(0x11);  /* SLPOUT */
    vTaskDelay(pdMS_TO_TICKS(500));

    disp_cmd(0x3A);  /* COLMOD — 16-bit color (RGB565) */
    disp_data_u8(0x55);

    /* Landscape: 320 wide, 240 tall — MX+MV rotation */
    disp_cmd(0x36);  /* MADCTL */
    disp_data_u8(0x60);

    /* Column address 0..319 */
    disp_cmd(0x2A);
    uint8_t caset[] = {0x00, 0x00, 0x01, 0x3F};
    disp_data(caset, 4);

    /* Row address 0..239 */
    disp_cmd(0x2B);
    uint8_t raset[] = {0x00, 0x00, 0x00, 0xEF};
    disp_data(raset, 4);

    disp_cmd(0x21);  /* INVON  — needed on most ST7789 panels */
    disp_cmd(0x13);  /* NORON  */
    vTaskDelay(pdMS_TO_TICKS(10));
    disp_cmd(0x29);  /* DISPON */
    vTaskDelay(pdMS_TO_TICKS(100));
}

/* ------------------------------------------------------------------ */
/* MAX31855 read                                                        */
/* ------------------------------------------------------------------ */
static void tc_read_one(spi_device_handle_t dev, hal_tc_reading_t *out) {
    uint8_t rx[4] = {0};
    spi_transaction_t t = {
        .length    = 32,
        .rx_buffer = rx,
    };
    esp_err_t err = spi_device_polling_transmit(dev, &t);
    if (err != ESP_OK) {
        out->temp_c = 0.0f;
        out->fault  = true;
        return;
    }
    uint32_t raw = ((uint32_t)rx[0] << 24) | ((uint32_t)rx[1] << 16)
                 | ((uint32_t)rx[2] <<  8) |  (uint32_t)rx[3];

    out->fault = (raw >> 16) & 0x1;
    if (out->fault) {
        out->temp_c = 0.0f;
        return;
    }
    int16_t temp_raw = (int16_t)((raw >> 18) & 0x3FFF);
    if (temp_raw & 0x2000) temp_raw |= (int16_t)0xC000; /* sign-extend 14-bit */
    out->temp_c = temp_raw * 0.25f;
}

/* ------------------------------------------------------------------ */
/* Encoder state machine                                               */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t  clk_pin, dt_pin, sw_pin;
    uint8_t  last_clk;
    bool     sw_last;
    uint32_t sw_press_ms;
    hal_enc_event_t cw, ccw, press, longp;
} enc_t;

static enc_t s_encs[2];
static QueueHandle_t s_out_queue;

static void enc_process(enc_t *e, uint8_t pin, uint8_t level, uint32_t now_ms) {
    if (pin == e->clk_pin) {
        if (level != e->last_clk) {
            e->last_clk = level;
            if (level == 0) {
                uint8_t dt = gpio_get_level(e->dt_pin);
                hal_enc_event_t ev = (dt != level) ? e->cw : e->ccw;
                xQueueSend(s_out_queue, &ev, 0);
            }
        }
    } else if (pin == e->sw_pin) {
        bool pressed = (level == 0);
        if (pressed && !e->sw_last) {          /* falling edge — button down */
            e->sw_press_ms = now_ms;
        } else if (!pressed && e->sw_last) {   /* rising edge — button up */
            uint32_t held = now_ms - e->sw_press_ms;
            hal_enc_event_t ev = (held >= 800) ? e->longp : e->press;
            xQueueSend(s_out_queue, &ev, 0);
        }
        e->sw_last = pressed;
    }
}

static void encoder_task(void *arg) {
    (void)arg;
    enc_isr_event_t raw;
    for (;;) {
        if (xQueueReceive(s_enc_queue, &raw, portMAX_DELAY)) {
            uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
            for (int i = 0; i < 2; i++)
                enc_process(&s_encs[i], raw.pin, raw.level, now);
        }
    }
}

/* ------------------------------------------------------------------ */
/* hal_init                                                            */
/* ------------------------------------------------------------------ */
void hal_init(void) {
    /* SPI bus */
    spi_bus_config_t buscfg = {
        .mosi_io_num     = SPI_MOSI,
        .miso_io_num     = SPI_MISO,
        .sclk_io_num     = SPI_SCLK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = 320 * 240 * 2,
    };
    spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);

    /* Display device (40 MHz, no MISO) */
    spi_device_interface_config_t disp_cfg = {
        .clock_speed_hz = 40 * 1000 * 1000,
        .mode           = 0,
        .spics_io_num   = DISP_CS,
        .queue_size     = 1,
    };
    spi_bus_add_device(SPI2_HOST, &disp_cfg, &s_disp_spi);

    /* TC1 device (5 MHz) */
    spi_device_interface_config_t tc1_cfg = {
        .clock_speed_hz = 5 * 1000 * 1000,
        .mode           = 0,
        .spics_io_num   = TC1_CS,
        .queue_size     = 1,
    };
    spi_bus_add_device(SPI2_HOST, &tc1_cfg, &s_tc1_spi);

    /* TC2 device */
    spi_device_interface_config_t tc2_cfg = tc1_cfg;
    tc2_cfg.spics_io_num = TC2_CS;
    spi_bus_add_device(SPI2_HOST, &tc2_cfg, &s_tc2_spi);

    /* Display auxiliary GPIOs */
    gpio_config_t gp = {
        .pin_bit_mask = (1ULL << DISP_DC) | (1ULL << DISP_RST) | (1ULL << DISP_BL),
        .mode         = GPIO_MODE_OUTPUT,
    };
    gpio_config(&gp);
    gpio_set_level(DISP_BL, 1);

    /* SSR GPIO with pull-down so heater is off during boot */
    gpio_config_t ssr_cfg = {
        .pin_bit_mask = (1ULL << SSR_GPIO),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
    };
    gpio_config(&ssr_cfg);
    gpio_set_level(SSR_GPIO, 0);

    s_ssr_win_start = (uint32_t)(esp_timer_get_time() / 1000);

    /* Fan LEDC */
    ledc_timer_config_t fan_tmr = {
        .speed_mode      = LEDC_SPEED,
        .timer_num       = FAN_TIMER,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .freq_hz         = 25000,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&fan_tmr);
    ledc_channel_config_t fan_ch = {
        .speed_mode = LEDC_SPEED,
        .channel    = FAN_CHANNEL,
        .timer_sel  = FAN_TIMER,
        .gpio_num   = FAN_GPIO,
        .duty       = 0,
    };
    ledc_channel_config(&fan_ch);

    /* Buzzer LEDC */
    ledc_timer_config_t buz_tmr = {
        .speed_mode      = LEDC_SPEED,
        .timer_num       = BUZZER_TIMER,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .freq_hz         = 2000,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&buz_tmr);
    ledc_channel_config_t buz_ch = {
        .speed_mode = LEDC_SPEED,
        .channel    = BUZZER_CHANNEL,
        .timer_sel  = BUZZER_TIMER,
        .gpio_num   = BUZZER_GPIO,
        .duty       = 0,
    };
    ledc_channel_config(&buz_ch);

    /* Encoder GPIOs + ISR */
    s_enc_queue = xQueueCreate(32, sizeof(enc_isr_event_t));
    s_out_queue = xQueueCreate(16, sizeof(hal_enc_event_t));

    s_encs[0] = (enc_t){
        .clk_pin = ENC_A_CLK, .dt_pin = ENC_A_DT, .sw_pin = ENC_A_SW,
        .cw = ENC_LEFT_CW, .ccw = ENC_LEFT_CCW,
        .press = ENC_LEFT_PRESS, .longp = ENC_LEFT_LONG,
    };
    s_encs[1] = (enc_t){
        .clk_pin = ENC_B_CLK, .dt_pin = ENC_B_DT, .sw_pin = ENC_B_SW,
        .cw = ENC_RIGHT_CW, .ccw = ENC_RIGHT_CCW,
        .press = ENC_RIGHT_PRESS, .longp = ENC_RIGHT_LONG,
    };

    gpio_config_t enc_cfg = {
        .pin_bit_mask = (1ULL << ENC_A_CLK) | (1ULL << ENC_A_DT) | (1ULL << ENC_A_SW)
                      | (1ULL << ENC_B_CLK) | (1ULL << ENC_B_DT) | (1ULL << ENC_B_SW),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .intr_type    = GPIO_INTR_ANYEDGE,
    };
    gpio_config(&enc_cfg);
    gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    uint32_t enc_pins[] = {ENC_A_CLK, ENC_A_DT, ENC_A_SW,
                           ENC_B_CLK, ENC_B_DT, ENC_B_SW};
    for (int i = 0; i < 6; i++)
        gpio_isr_handler_add(enc_pins[i], enc_isr, (void *)(uintptr_t)enc_pins[i]);

    xTaskCreate(encoder_task, "enc", 2048, NULL, 10, NULL);

    /* Initialize display */
    st7789_init();

    /* Init encoder starting states */
    for (int i = 0; i < 2; i++) {
        s_encs[i].last_clk    = gpio_get_level(s_encs[i].clk_pin);
        s_encs[i].sw_last     = false;
        s_encs[i].sw_press_ms = 0;
    }

    ESP_LOGI(TAG, "HAL init (hardware)");
}

/* ------------------------------------------------------------------ */

void hal_tick(void) {
    uint32_t now     = (uint32_t)(esp_timer_get_time() / 1000);
    uint32_t elapsed = now - s_ssr_win_start;
    uint32_t on_ms   = (uint32_t)(s_ssr_duty * SSR_WINDOW_MS);
    if (elapsed < SSR_WINDOW_MS) {
        gpio_set_level(SSR_GPIO, elapsed < on_ms ? 1 : 0);
    } else {
        s_ssr_win_start = now;
        gpio_set_level(SSR_GPIO, on_ms > 0 ? 1 : 0);
    }

    vTaskDelay(1);
}

bool     hal_running(void)    { return true; }
uint32_t hal_millis(void)     { return (uint32_t)(esp_timer_get_time() / 1000); }

void hal_display_flush(const uint16_t *fb) {
    /* Set write window to full screen */
    disp_cmd(0x2C); /* RAMWR */
    gpio_set_level(DISP_DC, 1);

    /* Transfer entire framebuffer in one DMA transaction */
    spi_transaction_t t = {
        .length    = 320 * 240 * 16,   /* bits */
        .tx_buffer = fb,
    };
    spi_device_polling_transmit(s_disp_spi, &t);
}

void hal_tc_read(hal_tc_reading_t *tc1, hal_tc_reading_t *tc2) {
    tc_read_one(s_tc1_spi, tc1);
    tc_read_one(s_tc2_spi, tc2);
}

void hal_ssr_set_duty(float duty) {
    s_ssr_duty = (duty < 0.0f) ? 0.0f : (duty > 1.0f) ? 1.0f : duty;
}

void hal_fan_set_pct(uint8_t pct) {
    uint32_t duty = (pct * 255) / 100;
    ledc_set_duty(LEDC_SPEED, FAN_CHANNEL, duty);
    ledc_update_duty(LEDC_SPEED, FAN_CHANNEL);
}

void hal_buzzer_on(uint16_t freq_hz) {
    ledc_set_freq(LEDC_SPEED, BUZZER_TIMER, freq_hz);
    ledc_set_duty(LEDC_SPEED, BUZZER_CHANNEL, 512); /* 50% */
    ledc_update_duty(LEDC_SPEED, BUZZER_CHANNEL);
}

void hal_buzzer_off(void) {
    ledc_set_duty(LEDC_SPEED, BUZZER_CHANNEL, 0);
    ledc_update_duty(LEDC_SPEED, BUZZER_CHANNEL);
}

hal_enc_event_t hal_enc_poll(void) {
    hal_enc_event_t ev = ENC_NONE;
    xQueueReceive(s_out_queue, &ev, 0);
    return ev;
}

#endif /* CONFIG_HOTPLATE_STUB_SENSORS */
