// SPDX-License-Identifier: MIT
// The 540x960 portrait status screen on the e-paper. Hardware independent: the host
// simulation renders it with the same LVGL version and the same 16-gray packing.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "led_logic.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LED_UI_WIDTH 540
#define LED_UI_HEIGHT 960
// Bytes of one 4-bit frame: two pixels per byte, the left pixel in the low nibble.
#define LED_UI_GRAY4_BYTES (LED_UI_WIDTH / 2 * LED_UI_HEIGHT)

typedef struct {
    led_settings_t settings;
    char ip[16]; // Empty while Wi-Fi is not connected
    bool hub;    // Connected to EspHub
    bool tunnel; // https://<device-slug>.esphub.sh is enabled
} led_ui_status_t;

typedef void (*led_ui_reader_t)(led_ui_status_t *status);

// Builds the screen on the default LVGL display and reads the status every 250 ms.
// Widgets change only when what they show changes, so the e-paper refreshes only then.
void led_ui_create(led_ui_reader_t read);

// E-paper refresh policy, shared with the host simulation: wait LED_EPD_SETTLE_MS after
// the last screen change, refresh at most every LED_EPD_MIN_INTERVAL_MS, and make the
// first and every LED_EPD_FULL_EVERY-th refresh a flashing one that clears ghosting.
#define LED_EPD_SETTLE_MS 500
#define LED_EPD_MIN_INTERVAL_MS 1500
#define LED_EPD_FULL_EVERY 10
bool led_epd_refresh_due(bool dirty, int64_t changed_ms, int64_t last_refresh_ms, int64_t now_ms);
bool led_epd_full_refresh(unsigned refreshes_done);

// Converts an RGB565 area to the e-paper's 16 grays in epdiy's 4-bit image layout
// (0 black, 15 white). dst_stride is in bytes; x0 is the area's first column.
void led_ui_pack_gray4(const lv_color_t *src, int x0, int width, int height, uint8_t *dst, int dst_stride);

#ifdef __cplusplus
}
#endif
