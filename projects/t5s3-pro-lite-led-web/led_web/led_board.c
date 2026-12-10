// SPDX-License-Identifier: MIT
#include "led_board.h"

#include <assert.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "epd_highlevel.h"
#include "epdiy.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "led_ui.h"
#include "lvgl.h"

#define LVGL_TICK_MS 10
#define EPD_POLL_MS 100
#define GRAY4_STRIDE (LED_UI_WIDTH / 2)
#define I2C_TIMEOUT_MS 50

#define PCA9535_REG_INPUT_1 0x01
#define PCA9535_REG_CONFIG_1 0x07
#define PCA9535_BIT_SIDE_BTN (1u << 2) // IO1_2: on-board side button S3, active low

#define BQ25896_REG_MISC 0x09
#define BQ25896_REG_STATUS 0x0B
#define BQ25896_BATFET_DIS (1u << 5)
#define BQ25896_BATFET_DLY (1u << 3)
#define BQ25896_VBUS_STAT_MASK 0xE0
#define BQ25896_PG_STAT (1u << 2)

static const char *TAG = "board";

static lv_disp_drv_t s_disp_drv;
static EpdiyHighlevelState s_hl;
static SemaphoreHandle_t s_frame_lock;
static SemaphoreHandle_t s_epd_lock;
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_pca9535;
static i2c_master_dev_handle_t s_bq25896;
static bool s_powering_off;
static uint8_t *s_gray4;           // The latest LVGL frame in 16 grays. Guarded by s_frame_lock
static bool s_frame_dirty;         // Guarded by s_frame_lock
static int64_t s_frame_changed_ms; // Guarded by s_frame_lock
static uint32_t s_duty = UINT32_MAX;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static esp_err_t i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *val)
{
    if (!dev) return ESP_ERR_INVALID_STATE;
    return i2c_master_transmit_receive(dev, &reg, 1, val, 1, I2C_TIMEOUT_MS);
}

static esp_err_t i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    if (!dev) return ESP_ERR_INVALID_STATE;
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(dev, buf, sizeof(buf), I2C_TIMEOUT_MS);
}

static void i2c_start(void)
{
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));

    const i2c_device_config_t pca_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = I2C_ADDR_PCA9535,
        .scl_speed_hz = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &pca_cfg, &s_pca9535));

    const i2c_device_config_t bq_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = I2C_ADDR_BQ25896,
        .scl_speed_hz = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &bq_cfg, &s_bq25896));
}

// --------------------------------------------------------------- e-paper ---

static void epd_start(void)
{
    const EpdI2cConfig i2c_override = {.bus_handle = s_i2c_bus};
    const EpdInitConfig init_cfg = {.i2c = &i2c_override};
    epd_init_with_config(&lilygo_board_s3, &ED047TC1, EPD_LUT_64K, &init_cfg);

    // epdiy's lilygo_board_s3 leaves PCA9535 IO1_2 (side button S3) configured as output;
    // restore it to input so reading S3 does not drive against the button.
    uint8_t cfg1 = 0;
    if (i2c_read_reg(s_pca9535, PCA9535_REG_CONFIG_1, &cfg1) == ESP_OK) {
        esp_err_t err = i2c_write_reg(s_pca9535, PCA9535_REG_CONFIG_1, (uint8_t)(cfg1 | PCA9535_BIT_SIDE_BTN));
        if (err != ESP_OK) ESP_LOGW(TAG, "PCA9535 S3 input config failed: %s", esp_err_to_name(err));
    }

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
        if (s_powering_off) continue;
        int64_t now = now_ms();
        xSemaphoreTake(s_frame_lock, portMAX_DELAY);
        bool due = !s_powering_off && led_epd_refresh_due(s_frame_dirty, s_frame_changed_ms, last_ms, now);
        if (due) {
            epd_draw_rotated_image(screen, s_gray4, epd_hl_get_framebuffer(&s_hl));
            s_frame_dirty = false;
        }
        xSemaphoreGive(s_frame_lock);
        if (!due) continue;

        xSemaphoreTake(s_epd_lock, portMAX_DELAY);
        if (!s_powering_off) {
            enum EpdDrawMode mode = led_epd_full_refresh(refreshes) ? MODE_GC16 : MODE_GL16;
            epd_poweron();
            enum EpdDrawError err = epd_hl_update_screen(&s_hl, mode, (int)epd_ambient_temperature());
            epd_poweroff();
            if (err != EPD_DRAW_SUCCESS) ESP_LOGE(TAG, "E-paper update failed: 0x%x", (unsigned)err);
            refreshes++;
            last_ms = now_ms();
        }
        xSemaphoreGive(s_epd_lock);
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

bool led_board_side_button_pressed(void)
{
    uint8_t val = 0;
    if (i2c_read_reg(s_pca9535, PCA9535_REG_INPUT_1, &val) != ESP_OK) return false;
    return (val & PCA9535_BIT_SIDE_BTN) == 0;
}

bool led_board_usb_connected(void)
{
    uint8_t st = 0;
    if (i2c_read_reg(s_bq25896, BQ25896_REG_STATUS, &st) != ESP_OK) return false;
    return (st & BQ25896_VBUS_STAT_MASK) != 0 || (st & BQ25896_PG_STAT) != 0;
}

void led_board_power_off(void)
{
    s_powering_off = true;
    ESP_LOGI(TAG, "Powering off T5S3 Pro Lite");

    // Turn off the warm front light immediately and hold BL_EN low.
    led_board_front_light_write(0);
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
    gpio_set_direction(PIN_FRONT_LIGHT, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_FRONT_LIGHT, 0);

    // Wait for any in-flight e-paper refresh, clear to white, and discharge EPD rails.
    xSemaphoreTake(s_epd_lock, portMAX_DELAY);
    epd_poweron();
    epd_clear();
    epd_poweroff();
    xSemaphoreGive(s_epd_lock);

    esp_wifi_stop();

    bool usb = led_board_usb_connected();
    uint8_t reg09 = 0;
    esp_err_t err = i2c_read_reg(s_bq25896, BQ25896_REG_MISC, &reg09);
    if (err == ESP_OK) {
        uint8_t next = (uint8_t)((reg09 & ~BQ25896_BATFET_DLY) | BQ25896_BATFET_DIS);
        err = i2c_write_reg(s_bq25896, BQ25896_REG_MISC, next);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BQ25896 ship mode write failed: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "BQ25896 BATFET_DIS=1 written (usb=%s)", usb ? "true" : "false");
    }

    // On battery, BQ25896 cuts SYS power here.
    vTaskDelay(pdMS_TO_TICKS(150));

    // If USB VBUS is present, SYS stays powered from USB until unplugged; enter deep sleep
    // so the board goes dark and quiet immediately, and wakes on BOOT/RST (or S4 on battery).
    ESP_LOGI(TAG, "Entering deep sleep while USB is connected");
    gpio_hold_en(PIN_FRONT_LIGHT);
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_ext0_wakeup(PIN_BOOT, 0);
    esp_deep_sleep_start();
}

// ----------------------------------------------------------------- setup ---

void led_board_init(void)
{
    gpio_hold_dis(PIN_FRONT_LIGHT);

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
    s_epd_lock = xSemaphoreCreateMutex();
    s_gray4 = heap_caps_calloc(1, LED_UI_GRAY4_BYTES, MALLOC_CAP_SPIRAM);
    lv_color_t *draw = heap_caps_malloc(LED_UI_WIDTH * LED_UI_HEIGHT * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    assert(s_frame_lock && s_epd_lock && s_gray4 && draw);

    i2c_start();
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
