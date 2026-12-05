// SPDX-License-Identifier: MIT
#include "led_logic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#define PI 3.14159265358979323846
#define BREATHE_PERIOD_MS 4000
#define BLINK_PERIOD_MS 1000
#define CANDLE_STEP_MS 90

static const struct {
    const char *id;
    const char *label;
} k_effects[LED_EFFECT_COUNT] = {
    [LED_EFFECT_STEADY] = {"steady", "Steady"},
    [LED_EFFECT_BREATHE] = {"breathe", "Breathe"},
    [LED_EFFECT_CANDLE] = {"candle", "Candle"},
    [LED_EFFECT_BLINK] = {"blink", "Blink"},
    [LED_EFFECT_OFF] = {"off", "Off"},
};

const uint8_t led_levels[LED_LEVEL_COUNT] = {10, 25, 50, 75, 100};

const char *led_effect_id(led_effect_t effect)
{
    return effect < LED_EFFECT_COUNT ? k_effects[effect].id : "off";
}

const char *led_effect_label(led_effect_t effect)
{
    return effect < LED_EFFECT_COUNT ? k_effects[effect].label : "Off";
}

bool led_effect_parse(const char *id, led_effect_t *out)
{
    for (int i = 0; id && i < LED_EFFECT_COUNT; ++i) {
        if (strcmp(id, k_effects[i].id) == 0) {
            *out = (led_effect_t)i;
            return true;
        }
    }
    return false;
}

uint8_t led_level_next(uint8_t current)
{
    for (int i = 0; i < LED_LEVEL_COUNT; ++i) {
        if (led_levels[i] > current) return led_levels[i];
    }
    return led_levels[0];
}

static uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// The effect's shape at now_ms, 0..1, before the brightness is applied.
static double effect_shape(led_effect_t effect, uint64_t now_ms)
{
    switch (effect) {
    case LED_EFFECT_STEADY:
        return 1.0;
    case LED_EFFECT_BREATHE: {
        double phase = (double)(now_ms % BREATHE_PERIOD_MS) / BREATHE_PERIOD_MS;
        double level = (1 - cos(2 * PI * phase)) / 2; // 0 at the start of a breath
        return 0.04 + 0.96 * level;
    }
    case LED_EFFECT_CANDLE: {
        // Smoothly interpolated random flicker of a flame.
        uint32_t step = (uint32_t)(now_ms / CANDLE_STEP_MS);
        double f = (double)(now_ms % CANDLE_STEP_MS) / CANDLE_STEP_MS;
        double a = (hash32(step) & 0xff) / 255.0;
        double b = (hash32(step + 1) & 0xff) / 255.0;
        return 0.55 + 0.45 * (a + (b - a) * f);
    }
    case LED_EFFECT_BLINK:
        return (now_ms % BLINK_PERIOD_MS) < BLINK_PERIOD_MS / 2 ? 1.0 : 0.0;
    default:
        return 0.0;
    }
}

double led_effect_output(const led_settings_t *settings, uint64_t now_ms)
{
    unsigned brightness = settings->brightness > 100 ? 100 : settings->brightness;
    return brightness / 100.0 * effect_shape(settings->effect, now_ms);
}

uint32_t led_pwm_duty(double output, uint32_t max_duty)
{
    if (!(output > 0)) return 0;
    if (output > 1) output = 1;
    uint32_t floor_duty = (max_duty * LED_PWM_MIN_PERMILLE + 999) / 1000;
    uint32_t duty = (uint32_t)(output * output * max_duty + 0.5);
    return duty < floor_duty ? floor_duty : duty;
}

void led_button_init(led_button_t *button, bool pressed, uint64_t now_ms)
{
    *button = (led_button_t){
        .raw = pressed,
        .pressed = pressed,
        // A button held at start-up does nothing until it is released.
        .long_reported = pressed,
        .raw_since = now_ms,
        .press_at = now_ms,
    };
}

led_btn_event_t led_button_update(led_button_t *button, bool pressed, uint64_t now_ms)
{
    if (pressed != button->raw) {
        button->raw = pressed;
        button->raw_since = now_ms;
    }
    if (button->raw != button->pressed && now_ms - button->raw_since >= LED_BTN_DEBOUNCE_MS) {
        button->pressed = button->raw;
        if (button->pressed) {
            button->press_at = now_ms;
            button->long_reported = false;
        } else if (!button->long_reported) {
            return LED_BTN_CLICK;
        }
    }
    if (button->pressed && !button->long_reported && now_ms - button->press_at >= LED_BTN_LONG_PRESS_MS) {
        button->long_reported = true;
        return LED_BTN_LONG_PRESS;
    }
    return LED_BTN_NONE;
}

void led_settings_next_effect(led_settings_t *settings)
{
    settings->effect = (led_effect_t)((settings->effect + 1) % LED_EFFECT_COUNT);
}

void led_settings_next_brightness(led_settings_t *settings)
{
    settings->brightness = led_level_next(settings->brightness);
    // A new level is not visible while the light is off.
    if (settings->effect == LED_EFFECT_OFF) settings->effect = LED_EFFECT_STEADY;
}

static bool fail(char *err, size_t err_len, const char *message)
{
    if (err && err_len) snprintf(err, err_len, "%s", message);
    return false;
}

bool led_settings_apply_json(led_settings_t *settings, const char *json, char *err, size_t err_len)
{
    cJSON *root = cJSON_Parse(json);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return fail(err, err_len, "expected a JSON object");
    }
    led_settings_t next = *settings;
    bool ok = true;
    const cJSON *item;

    if ((item = cJSON_GetObjectItemCaseSensitive(root, "next"))) {
        const char *what = cJSON_GetStringValue(item);
        if (what && strcmp(what, "effect") == 0) {
            led_settings_next_effect(&next);
        } else if (what && strcmp(what, "brightness") == 0) {
            led_settings_next_brightness(&next);
        } else {
            ok = fail(err, err_len, "next must be \"effect\" or \"brightness\"");
        }
    }
    if (ok && (item = cJSON_GetObjectItemCaseSensitive(root, "effect"))) {
        if (!led_effect_parse(cJSON_GetStringValue(item), &next.effect)) {
            ok = fail(err, err_len, "unknown effect");
        }
    }
    if (ok && (item = cJSON_GetObjectItemCaseSensitive(root, "brightness"))) {
        double v = cJSON_GetNumberValue(item);
        if (!cJSON_IsNumber(item) || v < 0 || v > 100) {
            ok = fail(err, err_len, "brightness must be 0..100");
        } else {
            next.brightness = (uint8_t)(v + 0.5);
        }
    }
    cJSON_Delete(root);
    if (ok) *settings = next;
    return ok;
}

int led_status_json(const led_settings_t *settings, const led_status_info_t *info, char *buf, size_t len)
{
    int n = snprintf(buf, len, "{\"board\":\"%s\",\"effect\":\"%s\",\"effects\":[", info->board,
                     led_effect_id(settings->effect));
    for (int i = 0; i < LED_EFFECT_COUNT && n >= 0 && (size_t)n < len; ++i) {
        n += snprintf(buf + n, len - n, "%s{\"id\":\"%s\",\"label\":\"%s\"}", i ? "," : "", k_effects[i].id,
                      k_effects[i].label);
    }
    if (n >= 0 && (size_t)n < len) {
        n += snprintf(buf + n, len - n, "],\"levels\":[");
    }
    for (int i = 0; i < LED_LEVEL_COUNT && n >= 0 && (size_t)n < len; ++i) {
        n += snprintf(buf + n, len - n, "%s%u", i ? "," : "", (unsigned)led_levels[i]);
    }
    if (n >= 0 && (size_t)n < len) {
        n += snprintf(buf + n, len - n, "],\"brightness\":%u,\"ip\":\"%s\",\"hub\":%s}",
                      (unsigned)settings->brightness, info->ip, info->hub_connected ? "true" : "false");
    }
    return n;
}
