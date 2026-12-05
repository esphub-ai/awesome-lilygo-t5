// SPDX-License-Identifier: MIT
#include "led_ui.h"

#include <stdio.h>
#include <string.h>

// Only multiples of 0x11 are used, so every color lands exactly on one of the 16 grays.
#define INK lv_color_hex(0x000000)
#define DARK lv_color_hex(0x444444)
#define MID lv_color_hex(0x888888)
#define LIGHT lv_color_hex(0xcccccc)
#define PALE lv_color_hex(0xeeeeee)
#define PAPER lv_color_hex(0xffffff)

#define GAUGE_SIZE 330
#define GAUGE_Y 128
#define SUN_RAYS 8
#define CHIP_W 92
#define CHIP_H 54
#define CHIP_GAP 8

static led_ui_reader_t s_read;
static led_ui_status_t s_shown;
static bool s_has_shown;

static lv_obj_t *s_hub_dot;
static lv_obj_t *s_hub_label;
static lv_obj_t *s_gauge;
static lv_obj_t *s_sun_core;
static lv_obj_t *s_sun_rays[SUN_RAYS];
static lv_obj_t *s_percent;
static lv_obj_t *s_effect;
static lv_obj_t *s_effect_index;
static lv_obj_t *s_chips[LED_EFFECT_COUNT];
static lv_obj_t *s_chip_labels[LED_EFFECT_COUNT];
static lv_obj_t *s_url;
static lv_obj_t *s_remote;
static lv_point_t s_ray_points[SUN_RAYS][2];

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *make_box(lv_obj_t *parent, int w, int h, int radius, lv_color_t bg, lv_color_t border, int border_w)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_radius(box, radius, 0);
    lv_obj_set_style_bg_color(box, bg, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(box, border, 0);
    lv_obj_set_style_border_width(box, border_w, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return box;
}

// Sets a label's text only when it differs, so nothing is redrawn needlessly.
static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void build_header(lv_obj_t *scr)
{
    lv_obj_t *title = make_label(scr, &lv_font_montserrat_20, INK, "T5S3 Pro Lite");
    lv_obj_set_pos(title, 32, 26);

    s_hub_label = make_label(scr, &lv_font_montserrat_20, INK, "EspHub offline");
    lv_obj_align(s_hub_label, LV_ALIGN_TOP_RIGHT, -32, 26);
    s_hub_dot = make_box(scr, 16, 16, LV_RADIUS_CIRCLE, PAPER, INK, 3);
    lv_obj_align_to(s_hub_dot, s_hub_label, LV_ALIGN_OUT_LEFT_MID, -10, 0);

    lv_obj_t *rule = make_box(scr, LED_UI_WIDTH - 64, 3, 0, INK, INK, 0);
    lv_obj_set_pos(rule, 32, 72);
}

static void build_gauge(lv_obj_t *scr)
{
    lv_obj_t *caption = make_label(scr, &lv_font_montserrat_16, DARK, "FRONT LIGHT");
    lv_obj_set_style_text_letter_space(caption, 3, 0);
    lv_obj_align(caption, LV_ALIGN_TOP_MID, 0, 96);

    s_gauge = lv_arc_create(scr);
    lv_obj_set_size(s_gauge, GAUGE_SIZE, GAUGE_SIZE);
    lv_obj_align(s_gauge, LV_ALIGN_TOP_MID, 0, GAUGE_Y);
    lv_arc_set_rotation(s_gauge, 135);
    lv_arc_set_bg_angles(s_gauge, 0, 270);
    lv_arc_set_range(s_gauge, 0, 100);
    lv_arc_set_value(s_gauge, 0);
    lv_obj_remove_style(s_gauge, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(s_gauge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(s_gauge, 0, 0);
    lv_obj_set_style_arc_width(s_gauge, 18, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_gauge, LIGHT, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_gauge, 18, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_gauge, INK, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_gauge, true, LV_PART_INDICATOR);

    // A sun: filled with rays while the light is on, an empty ring while it is off.
    const int cx = LED_UI_WIDTH / 2;
    const int cy = GAUGE_Y + 108;
    s_sun_core = make_box(scr, 46, 46, LV_RADIUS_CIRCLE, INK, INK, 5);
    lv_obj_set_pos(s_sun_core, cx - 23, cy - 23);
    // Ray directions in 1/1000: up, then clockwise in 45 degree steps.
    static const int16_t dirs[SUN_RAYS][2] = {{0, -1000}, {707, -707}, {1000, 0}, {707, 707},
                                              {0, 1000},  {-707, 707}, {-1000, 0}, {-707, -707}};
    for (int i = 0; i < SUN_RAYS; ++i) {
        for (int end = 0; end < 2; ++end) {
            int r = end ? 48 : 35;
            s_ray_points[i][end] = (lv_point_t){(lv_coord_t)(cx + r * dirs[i][0] / 1000),
                                                (lv_coord_t)(cy + r * dirs[i][1] / 1000)};
        }
        s_sun_rays[i] = lv_line_create(scr);
        lv_line_set_points(s_sun_rays[i], s_ray_points[i], 2);
        lv_obj_set_style_line_width(s_sun_rays[i], 6, 0);
        lv_obj_set_style_line_color(s_sun_rays[i], INK, 0);
        lv_obj_set_style_line_rounded(s_sun_rays[i], true, 0);
    }

    s_percent = make_label(scr, &lv_font_montserrat_48, INK, "0%");
    lv_obj_align(s_percent, LV_ALIGN_TOP_MID, 0, GAUGE_Y + 172);
    lv_obj_t *unit = make_label(scr, &lv_font_montserrat_16, DARK, "brightness");
    lv_obj_align(unit, LV_ALIGN_TOP_MID, 0, GAUGE_Y + 232);

    s_effect = make_label(scr, &lv_font_montserrat_48, INK, "");
    lv_obj_align(s_effect, LV_ALIGN_TOP_MID, 0, GAUGE_Y + GAUGE_SIZE + 4);
    s_effect_index = make_label(scr, &lv_font_montserrat_16, DARK, "");
    lv_obj_align(s_effect_index, LV_ALIGN_TOP_MID, 0, GAUGE_Y + GAUGE_SIZE + 64);
}

static void build_chips(lv_obj_t *scr)
{
    const int total = LED_EFFECT_COUNT * CHIP_W + (LED_EFFECT_COUNT - 1) * CHIP_GAP;
    const int x0 = (LED_UI_WIDTH - total) / 2;
    for (int i = 0; i < LED_EFFECT_COUNT; ++i) {
        s_chips[i] = make_box(scr, CHIP_W, CHIP_H, CHIP_H / 2, PAPER, INK, 3);
        lv_obj_set_pos(s_chips[i], x0 + i * (CHIP_W + CHIP_GAP), 584);
        s_chip_labels[i] = make_label(s_chips[i], &lv_font_montserrat_16, INK, led_effect_label((led_effect_t)i));
        lv_obj_center(s_chip_labels[i]);
    }
}

static void build_web(lv_obj_t *scr)
{
    lv_obj_t *card = make_box(scr, LED_UI_WIDTH - 64, 170, 18, PALE, LIGHT, 2);
    lv_obj_set_pos(card, 32, 672);
    lv_obj_t *caption = make_label(card, &lv_font_montserrat_16, DARK, "WEB CONTROL");
    lv_obj_set_style_text_letter_space(caption, 3, 0);
    lv_obj_set_pos(caption, 24, 20);
    s_url = make_label(card, &lv_font_montserrat_28, INK, "");
    lv_obj_set_pos(s_url, 24, 54);
    s_remote = make_label(card, &lv_font_montserrat_16, DARK, "");
    lv_obj_set_width(s_remote, LED_UI_WIDTH - 64 - 48);
    lv_label_set_long_mode(s_remote, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_remote, 24, 104);
}

static void build_footer(lv_obj_t *scr)
{
    lv_obj_t *key = make_box(scr, 86, 40, 10, INK, INK, 0);
    lv_obj_set_pos(key, 32, 876);
    lv_obj_t *key_label = make_label(key, &lv_font_montserrat_16, PAPER, "BOOT");
    lv_obj_center(key_label);
    lv_obj_t *hint = make_label(scr, &lv_font_montserrat_16, INK, "Click: next effect\nHold: next brightness");
    lv_obj_set_style_text_line_space(hint, 4, 0);
    lv_obj_set_pos(hint, 134, 872);
}

static void show(const led_ui_status_t *st)
{
    bool first = !s_has_shown;
    const led_settings_t *now = &st->settings;
    char text[96];

    if (first || st->hub != s_shown.hub) {
        set_text(s_hub_label, st->hub ? "EspHub online" : "EspHub offline");
        lv_obj_set_style_bg_color(s_hub_dot, st->hub ? INK : PAPER, 0);
        lv_obj_align_to(s_hub_dot, s_hub_label, LV_ALIGN_OUT_LEFT_MID, -10, 0);
    }

    bool lit = now->effect != LED_EFFECT_OFF && now->brightness > 0;
    if (first || now->brightness != s_shown.settings.brightness || now->effect != s_shown.settings.effect) {
        lv_arc_set_value(s_gauge, lit ? now->brightness : 0);
        snprintf(text, sizeof(text), "%u%%", (unsigned)now->brightness);
        set_text(s_percent, text);
        lv_obj_set_style_text_color(s_percent, lit ? INK : MID, 0);
        lv_obj_set_style_bg_color(s_sun_core, lit ? INK : PAPER, 0);
        lv_obj_set_style_border_color(s_sun_core, lit ? INK : MID, 0);
        for (int i = 0; i < SUN_RAYS; ++i) {
            if (lit) {
                lv_obj_clear_flag(s_sun_rays[i], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_sun_rays[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
    }

    if (first || now->effect != s_shown.settings.effect) {
        set_text(s_effect, led_effect_label(now->effect));
        snprintf(text, sizeof(text), "Effect %d of %d", (int)now->effect + 1, (int)LED_EFFECT_COUNT);
        set_text(s_effect_index, text);
        for (int i = 0; i < LED_EFFECT_COUNT; ++i) {
            bool active = i == (int)now->effect;
            lv_obj_set_style_bg_color(s_chips[i], active ? INK : PAPER, 0);
            lv_obj_set_style_text_color(s_chip_labels[i], active ? PAPER : INK, 0);
        }
    }

    if (first || strcmp(st->ip, s_shown.ip) != 0 || st->tunnel != s_shown.tunnel) {
        if (st->ip[0]) {
            snprintf(text, sizeof(text), "http://%s/", st->ip);
            set_text(s_url, text);
            set_text(s_remote, st->tunnel ? "Remote: https://<device-slug>.esphub.sh\nsigned in with your EspHub account"
                                          : "On this Wi-Fi network");
        } else {
            set_text(s_url, "Connecting to Wi-Fi...");
            set_text(s_remote, "Add a network in EspHub. The address appears here.");
        }
    }

    s_shown = *st;
    s_has_shown = true;
}

static void on_timer(lv_timer_t *timer)
{
    (void)timer;
    led_ui_status_t st;
    memset(&st, 0, sizeof(st));
    s_read(&st);
    show(&st);
}

void led_ui_create(led_ui_reader_t read)
{
    s_read = read;
    s_has_shown = false;
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, PAPER, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    build_header(scr);
    build_gauge(scr);
    build_chips(scr);
    build_web(scr);
    build_footer(scr);

    on_timer(NULL);
    lv_timer_create(on_timer, 250, NULL);
}

bool led_epd_refresh_due(bool dirty, int64_t changed_ms, int64_t last_refresh_ms, int64_t now_ms)
{
    return dirty && now_ms - changed_ms >= LED_EPD_SETTLE_MS && now_ms - last_refresh_ms >= LED_EPD_MIN_INTERVAL_MS;
}

bool led_epd_full_refresh(unsigned refreshes_done)
{
    return refreshes_done % LED_EPD_FULL_EVERY == 0;
}

void led_ui_pack_gray4(const lv_color_t *src, int x0, int width, int height, uint8_t *dst, int dst_stride)
{
    for (int y = 0; y < height; ++y) {
        uint8_t *row = dst + (size_t)y * dst_stride;
        for (int x = 0; x < width; ++x) {
            unsigned gray = lv_color_brightness(src[(size_t)y * width + x]);
            uint8_t level = (uint8_t)((gray * 15 + 127) / 255);
            int col = x0 + x;
            uint8_t *byte = &row[col / 2];
            *byte = (col & 1) ? (uint8_t)((*byte & 0x0f) | (level << 4)) : (uint8_t)((*byte & 0xf0) | level);
        }
    }
}
