// SPDX-License-Identifier: MIT
#include "led_board.h"

#include <assert.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "epd_highlevel.h"
#include "epdiy.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "led_ui.h"
#include "lvgl.h"

#define LVGL_TICK_MS 10
#define EPD_POLL_MS 100
#define GRAY4_STRIDE (LED_UI_WIDTH / 2)

static const char *TAG = "board";

static lv_disp_drv_t s_disp_drv;
static EpdiyHighlevelState s_hl;
static SemaphoreHandle_t s_frame_lock;
static uint8_t *s_gray4;           // The latest LVGL frame in 16 grays. Guarded by s_frame_lock
static bool s_frame_dirty;         // Guarded by s_frame_lock
static int64_t s_frame_changed_ms; // Guarded by s_frame_lock
static uint32_t s_duty = UINT32_MAX;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// --------------------------------------------------------------- e-paper ---

static void epd_start(void)
{
    epd_init(&lilygo_board_s3, &ED047TC1, EPD_LUT_64K);
    epd_set_vcom(EPD_VCOM_MV);
    s_hl = epd_hl_init(EPD_BUILTIN_WAVEFORM);
    epd_set_rotation(EPD_ROT_INVERTED_PORTRAIT);
    epd_set_lcd_pixel_clock_MHz(EPD_PIXEL_CLOCK_MHZ);
    assert(epd_rotated_display_width() == LED_UI_WIDTH && epd_rotated_display_height() == LED_UI_HEIGHT);

    // Start from a white panel so the first update can rely on epdiy's white back buffer.
    epd_poweron();
    epd_clear();
    epd_poweroff();
}

static void epd_task(void *arg)
{
    (void)arg;
    unsigned refreshes = 0;
    int64_t last_ms = -LED_EPD_MIN_INTERVAL_MS;
    const EpdRect screen = {.x = 0, .y = 0, .width = LED_UI_WIDTH, .height = LED_UI_HEIGHT};
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(EPD_POLL_MS));
        int64_t now = now_ms();
        xSemaphoreTake(s_frame_lock, portMAX_DELAY);
        bool due = led_epd_refresh_due(s_frame_dirty, s_frame_changed_ms, last_ms, now);
        if (due) {
            epd_draw_rotated_image(screen, s_gray4, epd_hl_get_framebuffer(&s_hl));
            s_frame_dirty = false;
        }
        xSemaphoreGive(s_frame_lock);
        if (!due) continue;

        enum EpdDrawMode mode = led_epd_full_refresh(refreshes) ? MODE_GC16 : MODE_GL16;
        epd_poweron();
        enum EpdDrawError err = epd_hl_update_screen(&s_hl, mode, (int)epd_ambient_temperature());
        epd_poweroff();
        if (err != EPD_DRAW_SUCCESS) ESP_LOGE(TAG, "E-paper update failed: 0x%x", (unsigned)err);
        refreshes++;
        last_ms = now_ms();
    }
}

// ------------------------------------------------------------------ LVGL ---

static void lvgl_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *pixels)
{
    int width = area->x2 - area->x1 + 1;
    int height = area->y2 - area->y1 + 1;
    xSemaphoreTake(s_frame_lock, portMAX_DELAY);
    led_ui_pack_gray4(pixels, area->x1, width, height, s_gray4 + (size_t)area->y1 * GRAY4_STRIDE, GRAY4_STRIDE);
    s_frame_dirty = true;
    s_frame_changed_ms = now_ms();
    xSemaphoreGive(s_frame_lock);
    lv_disp_flush_ready(drv);
}

static void lvgl_tick(void *arg)
{
    (void)arg;
    lv_tick_inc(LVGL_TICK_MS);
}

static void lvgl_task(void *arg)
{
    (void)arg;
    while (1) {
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void led_board_start_lvgl(void)
{
    xTaskCreate(lvgl_task, "lvgl", 6144, NULL, 2, NULL);
    xTaskCreate(epd_task, "epd", 4096, NULL, 3, NULL);
}

// ----------------------------------------------------- front light, BOOT ---

void led_board_front_light_write(uint32_t duty)
{
    if (duty > FRONT_LIGHT_MAX_DUTY) duty = FRONT_LIGHT_MAX_DUTY;
    if (duty == s_duty) return;
    s_duty = duty;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

bool led_board_boot_pressed(void)
{
    return gpio_get_level(PIN_BOOT) == 0;
}

// ----------------------------------------------------------------- setup ---

void led_board_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = FRONT_LIGHT_PWM_BITS,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = FRONT_LIGHT_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    const ledc_channel_config_t channel = {
        .gpio_num = PIN_FRONT_LIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
    s_duty = 0;

    const gpio_config_t button = {
        .pin_bit_mask = 1ULL << PIN_BOOT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&button));

    s_frame_lock = xSemaphoreCreateMutex();
    s_gray4 = heap_caps_calloc(1, LED_UI_GRAY4_BYTES, MALLOC_CAP_SPIRAM);
    lv_color_t *draw = heap_caps_malloc(LED_UI_WIDTH * LED_UI_HEIGHT * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    assert(s_frame_lock && s_gray4 && draw);

    epd_start();

    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    lv_disp_draw_buf_init(&draw_buf, draw, NULL, LED_UI_WIDTH * LED_UI_HEIGHT);
    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.draw_buf = &draw_buf;
    s_disp_drv.flush_cb = lvgl_flush;
    s_disp_drv.hor_res = LED_UI_WIDTH;
    s_disp_drv.ver_res = LED_UI_HEIGHT;
    lv_disp_drv_register(&s_disp_drv);

    const esp_timer_create_args_t tick_args = {.callback = lvgl_tick, .name = "lvgl_tick"};
    esp_timer_handle_t tick;
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &tick));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tick, LVGL_TICK_MS * 1000));
    ESP_LOGI(TAG, "E-paper %dx%d ready", epd_rotated_display_width(), epd_rotated_display_height());
}
