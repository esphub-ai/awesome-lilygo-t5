// SPDX-License-Identifier: MIT
// Hardware-independent part of the T5S3 Pro Lite LED Web app: front-light effects,
// the BOOT button state machine and the JSON state API. The host simulation compiles
// this file unchanged.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The front light is one warm-white LED string, so an effect only shapes its level.
typedef enum {
    LED_EFFECT_STEADY,
    LED_EFFECT_BREATHE,
    LED_EFFECT_CANDLE,
    LED_EFFECT_BLINK,
    LED_EFFECT_OFF,
    LED_EFFECT_COUNT,
} led_effect_t;

// What the user chooses. Brightness is a percentage of the full LED current.
typedef struct {
    led_effect_t effect;
    uint8_t brightness;
} led_settings_t;

#define LED_DEFAULT_BRIGHTNESS 50
#define LED_SETTINGS_DEFAULT() ((led_settings_t){.effect = LED_EFFECT_STEADY, .brightness = LED_DEFAULT_BRIGHTNESS})

// "steady", "breathe", ...: the names used by the web API and the led command.
const char *led_effect_id(led_effect_t effect);
// "Steady", "Breathe", ...: the names shown on the screen and in the web page.
const char *led_effect_label(led_effect_t effect);
bool led_effect_parse(const char *id, led_effect_t *out);

// Holding BOOT steps through these brightness levels.
#define LED_LEVEL_COUNT 5
#define LED_STATUS_JSON_MAX 640
extern const uint8_t led_levels[LED_LEVEL_COUNT];
// The first level above current, or the first level after the last one.
uint8_t led_level_next(uint8_t current);

// The light output at now_ms as a fraction of full brightness, 0..1.
double led_effect_output(const led_settings_t *settings, uint64_t now_ms);

// PWM duty for an output fraction. Perceived brightness grows roughly with the square
// root of the LED current, so the duty follows output^2. Any output above zero gets at
// least LED_PWM_MIN_PERMILLE of max_duty so the dimmest steps stay visible.
#define LED_PWM_MIN_PERMILLE 10
uint32_t led_pwm_duty(double output, uint32_t max_duty);

// BOOT button: debounced, a short press is a click, holding it is a long press.
typedef enum {
    LED_BTN_NONE,
    LED_BTN_CLICK,
    LED_BTN_LONG_PRESS,
} led_btn_event_t;

#define LED_BTN_DEBOUNCE_MS 30
#define LED_BTN_LONG_PRESS_MS 700

typedef struct {
    bool raw;            // Last sampled level, true while pressed
    bool pressed;        // Debounced level
    bool long_reported;  // The current press already fired LED_BTN_LONG_PRESS
    uint64_t raw_since;  // When raw last changed
    uint64_t press_at;   // When the debounced press started
} led_button_t;

void led_button_init(led_button_t *button, bool pressed, uint64_t now_ms);
led_btn_event_t led_button_update(led_button_t *button, bool pressed, uint64_t now_ms);

// What a click and a long press do.
void led_settings_next_effect(led_settings_t *settings);
// Next brightness level. Off switches to Steady so the new level shows.
void led_settings_next_brightness(led_settings_t *settings);

// Applies a JSON object such as {"effect":"breathe","brightness":75}, or {"next":"effect"}
// and {"next":"brightness"}. Fields that are absent keep their value. On error the
// settings are unchanged and err holds a message.
bool led_settings_apply_json(led_settings_t *settings, const char *json, char *err, size_t err_len);

typedef struct {
    const char *board; // "T5S3 Pro Lite"
    const char *ip;    // "" while offline
    bool hub_connected;
} led_status_info_t;

// {"board":...,"effect":...,"effects":[...],"levels":[...],"brightness":50,"ip":...,"hub":true}
// Returns the length like snprintf.
int led_status_json(const led_settings_t *settings, const led_status_info_t *info, char *buf, size_t len);

#ifdef __cplusplus
}
#endif
