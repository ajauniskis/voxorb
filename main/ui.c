#include "ui.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

#include "audio_capture.h"
#include "battery.h"
#include "bsp/esp-bsp.h"
#if CONFIG_VOXORB_USB_CDC_LOG
#include "esp_heap_caps.h"
#endif
#include "esp_log.h"
#include "esp_timer.h"
#include "mic_mute.h"
#include "tusb.h"

static const char *TAG = "voxorb_ui";

// The host pulls audio every 10 ms while streaming, so 500 ms without a pull means it stopped.
#define STREAM_TIMEOUT_US (500 * 1000)
#define NO_HOST_DURATION_US (3 * 1000 * 1000)
#define METER_WINDOW_US (100 * 1000)
#define METER_WIDTH 186
#define COLOR_IDLE 0xA4ADA8
#define COLOR_STREAMING 0x55E994
#define COLOR_MUTED 0xFF666D
#define COLOR_LABEL 0xF3F5F4
#define COLOR_BATTERY_CASE 0x101311
#define COLOR_BATTERY_FILL 0x626C67
#define COLOR_METER_TRACK 0x262E29

static _Atomic int64_t s_last_pull_us;
static lv_obj_t *s_main_screen;
static lv_obj_t *s_mic_capsule;
static lv_obj_t *s_mic_cradle;
static lv_obj_t *s_mic_stem;
static lv_obj_t *s_mic_base;
static lv_obj_t *s_mic_slash;
static lv_obj_t *s_mute_label;
static lv_obj_t *s_meter;
static lv_obj_t *s_battery_fill;
static lv_obj_t *s_battery_slash;
static lv_obj_t *s_battery_bolt;
static lv_obj_t *s_battery_numbers[5];
static lv_obj_t *s_no_host;
static int64_t s_no_host_until_us;
static int64_t s_meter_due_us;
static unsigned s_peak_revision;

void ui_reset_mic_stream(void)
{
    atomic_store_explicit(&s_last_pull_us, 0, memory_order_relaxed);
}

void ui_note_mic_pull(void)
{
    if (!tud_ready()) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    const int64_t previous = atomic_load_explicit(&s_last_pull_us, memory_order_relaxed);
    if (!previous || now - previous >= STREAM_TIMEOUT_US) {
        audio_capture_reset_peak();
    }
    atomic_store_explicit(&s_last_pull_us, now, memory_order_relaxed);
}

static void update_mic(bool muted, bool streaming)
{
    const uint32_t state_color = muted ? COLOR_MUTED : streaming ? COLOR_STREAMING : COLOR_IDLE;
    static uint32_t last_color;
    if (state_color != last_color) {
        const lv_color_t color = lv_color_hex(state_color);
        lv_obj_set_style_bg_color(s_mic_capsule, color, 0);
        lv_obj_set_style_arc_color(s_mic_cradle, color, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_mic_stem, color, 0);
        lv_obj_set_style_bg_color(s_mic_base, color, 0);
        lv_obj_set_hidden(s_mic_slash, !muted);
        lv_label_set_text_static(s_mute_label, muted ? "Muted" : "Unmuted");
        last_color = state_color;
    }
}

static void update_meter(bool enabled, int64_t now)
{
    const unsigned revision = audio_capture_peak_revision();
    if (!enabled || revision != s_peak_revision) {
        lv_bar_set_value(s_meter, 0, LV_ANIM_OFF);
        s_meter_due_us = 0;
        s_peak_revision = revision;
    }
    if (!enabled) {
        return;
    }
    if (!s_meter_due_us) {
        s_meter_due_us = now + METER_WINDOW_US;
    } else if (now >= s_meter_due_us) {
        const unsigned peak = audio_capture_take_peak();
        // A peak of 130 is just below -48 dBFS for signed 16-bit PCM.
        const int width = peak <= 130 ? 0 :
            (int)ceilf(METER_WIDTH * (1.0f + 20.0f / 48.0f * log10f(peak / 32768.0f)));
        if (audio_capture_peak_revision() == revision) {
            lv_bar_set_value(s_meter, width, LV_ANIM_OFF);
        }
        s_meter_due_us = now + METER_WINDOW_US;
    }
}

static void update_battery(void)
{
    static battery_status_t previous = { .percent = INT8_MIN };
    static char text[4];
    const battery_status_t status = battery_status();
    if (status.percent == previous.percent && status.charging == previous.charging) {
        return;
    }

    const bool present = status.percent >= 0;
    lv_bar_set_value(s_battery_fill, present ? status.percent : 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_battery_fill,
                              lv_color_hex(status.charging ? COLOR_STREAMING : COLOR_BATTERY_FILL),
                              LV_PART_INDICATOR);
    lv_obj_set_hidden(s_battery_bolt, !status.charging);
    lv_obj_set_hidden(s_battery_slash, status.percent != BATTERY_ABSENT);
    if (present) {
        snprintf(text, sizeof(text), "%u", (unsigned)(uint8_t)status.percent);
    }
    const char *label = present ? text : status.percent == BATTERY_UNKNOWN ? "?" : "";
    for (size_t i = 0; i < sizeof(s_battery_numbers) / sizeof(s_battery_numbers[0]); ++i) {
        lv_label_set_text_static(s_battery_numbers[i], label);
    }
    previous = status;
}

static void update_screen(void)
{
    // A bus reset clears TinyUSB's mounted state without an unmount callback.
    const bool host_active = tud_ready();
    const int64_t now = esp_timer_get_time();
    const int64_t last_pull = atomic_load_explicit(&s_last_pull_us, memory_order_relaxed);
    const bool streaming = host_active && last_pull && now - last_pull < STREAM_TIMEOUT_US;
    const bool muted = audio_capture_is_muted();
    if (host_active) {
        s_no_host_until_us = 0;
    }
    lv_obj_set_hidden(s_main_screen, !host_active);
    lv_obj_set_hidden(s_no_host, host_active || now >= s_no_host_until_us);
    update_mic(muted, streaming);
    update_meter(streaming && !muted, now);
    update_battery();
}

static void light_first_frame(lv_event_t *event)
{
    lv_display_t *display = lv_event_get_current_target(event);
    lv_display_remove_event_cb_with_user_data(display, light_first_frame, NULL);
    if (bsp_display_backlight_on() != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set display brightness");
    }
}

static void refresh_screen(lv_timer_t *timer)
{
    (void)timer;
    update_screen();
}

#if CONFIG_VOXORB_USB_CDC_LOG
static lv_indev_t *s_debug_pointer;
static lv_point_t s_debug_point;
static lv_indev_state_t s_debug_state;

static void read_debug_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point = s_debug_point;
    data->state = s_debug_state;
}

bool ui_debug_tap(int x, int y)
{
    if (x < 0 || x >= BSP_LCD_H_RES || y < 0 || y >= BSP_LCD_V_RES ||
        bsp_display_lock(100) != ESP_OK) {
        return false;
    }

    if (!s_debug_pointer) {
        bsp_display_unlock();
        return false;
    }
    update_screen();
    s_debug_point = (lv_point_t){x, y};
    s_debug_state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(s_debug_pointer);
    s_debug_state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(s_debug_pointer);
    update_screen();
    bsp_display_unlock();
    return true;
}

bool ui_debug_snapshot(lv_draw_buf_t *image)
{
    const lv_color_format_t format = LV_COLOR_FORMAT_RGB565;
    const uint32_t stride = lv_draw_buf_width_to_stride(BSP_LCD_H_RES, format);
    if (!stride) {
        return false;
    }
    const uint32_t size = stride * BSP_LCD_V_RES;
    // The full-screen buffer exceeds LVGL's internal heap.
    uint8_t *pixels = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pixels) {
        return false;
    }

    bool ok = false;
    if (bsp_display_lock(100) == ESP_OK) {
        lv_obj_t *screen = s_main_screen ? lv_screen_active() : NULL;
        if (screen &&
            lv_draw_buf_init(image, BSP_LCD_H_RES, BSP_LCD_V_RES, format, stride, pixels, size) == LV_RESULT_OK) {
            update_screen();
            ok = lv_snapshot_take_to_draw_buf(screen, format, image) == LV_RESULT_OK &&
                 image->header.w == BSP_LCD_H_RES && image->header.h == BSP_LCD_V_RES;
        }
        bsp_display_unlock();
    }
    if (!ok) {
        free(pixels);
    }
    return ok;
}
#endif

static void mute_button_event(lv_event_t *event)
{
    (void)event;
    if (tud_ready()) {
        mic_mute_toggle();
    }
}

static void no_host_tap_event(lv_event_t *event)
{
    (void)event;
    if (!tud_ready()) {
        s_no_host_until_us = esp_timer_get_time() + NO_HOST_DURATION_US;
        update_screen();
    }
}

// Offsets are from the parent's center.
static lv_obj_t *icon_rect(lv_obj_t *parent, lv_coord_t w, lv_coord_t h, lv_coord_t x, lv_coord_t y,
                           lv_coord_t radius, lv_color_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_size(obj, w, h);
    lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    return obj;
}

static lv_obj_t *create_no_host_message(lv_obj_t *screen)
{
    lv_obj_t *message = lv_obj_create(screen);
    lv_obj_remove_style_all(message);
    lv_obj_set_clickable(message, false);
    lv_obj_set_scrollable(message, false);
    lv_obj_set_size(message, 160, 108);
    lv_obj_center(message);

    const lv_color_t white = lv_color_white();
    const lv_color_t black = lv_color_black();
    icon_rect(message, 30, 20, 0, -42, 3, white);
    icon_rect(message, 44, 32, 0, -20, 6, white);
    icon_rect(message, 8, 16, 0, 0, 3, white);
    icon_rect(message, 5, 6, -6, -44, 1, black);
    icon_rect(message, 5, 6, 6, -44, 1, black);

    lv_obj_t *label = lv_label_create(message);
    lv_label_set_text(label, "No host");
    lv_obj_set_style_text_color(label, white, 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, 0);
    return message;
}

static lv_obj_t *create_bar(lv_obj_t *parent, int width, int height, int radius,
                            lv_color_t track, lv_color_t fill)
{
    lv_obj_t *bar = lv_bar_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_clickable(bar, false);
    lv_obj_set_size(bar, width, height);
    lv_obj_set_style_radius(bar, radius, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, track, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, radius, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar, fill, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
    return bar;
}

static lv_obj_t *rotate_icon_rect(lv_obj_t *parent, int w, int h, int x, int y, int angle, lv_color_t color)
{
    lv_obj_t *rect = icon_rect(parent, w, h, x, y, LV_RADIUS_CIRCLE, color);
    lv_obj_set_style_transform_pivot_x(rect, w / 2, 0);
    lv_obj_set_style_transform_pivot_y(rect, h / 2, 0);
    lv_obj_set_style_transform_rotation(rect, angle, 0);
    return rect;
}

static void create_mic_button(lv_obj_t *screen)
{
    lv_obj_t *button = lv_button_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, 252, 214);
    lv_obj_align(button, LV_ALIGN_CENTER, 0, 9);
    lv_obj_add_event_cb(button, mute_button_event, LV_EVENT_CLICKED, NULL);
    // A tap can still reach the mic button if USB went inactive during the press.
    lv_obj_add_event_cb(button, no_host_tap_event, LV_EVENT_SHORT_CLICKED, NULL);

    const lv_color_t idle = lv_color_hex(COLOR_IDLE);
    s_mic_capsule = icon_rect(button, 34, 65, 0, -52, LV_RADIUS_CIRCLE, idle);
    s_mic_stem = icon_rect(button, 7, 22, 0, 4, 0, idle);
    s_mic_base = icon_rect(button, 34, 7, 0, 17, LV_RADIUS_CIRCLE, idle);

    s_mic_cradle = lv_arc_create(button);
    lv_obj_remove_style_all(s_mic_cradle);
    lv_obj_set_clickable(s_mic_cradle, false);
    lv_obj_set_scrollable(s_mic_cradle, false);
    lv_arc_set_bg_angles(s_mic_cradle, 0, 180);
    lv_obj_set_size(s_mic_cradle, 74, 74);
    lv_obj_align(s_mic_cradle, LV_ALIGN_CENTER, 0, -38);
    lv_obj_set_style_arc_width(s_mic_cradle, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_mic_cradle, idle, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_mic_cradle, true, LV_PART_MAIN);

    s_mic_slash = rotate_icon_rect(button, 105, 13, 0, -34, 450, lv_color_black());
    rotate_icon_rect(s_mic_slash, 105, 8, 0, 2, 0, lv_color_hex(COLOR_MUTED));

    s_mute_label = lv_label_create(button);
    lv_obj_set_clickable(s_mute_label, false);
    lv_obj_set_style_text_color(s_mute_label, lv_color_hex(COLOR_LABEL), 0);
    lv_obj_set_style_text_font(s_mute_label, &lv_font_montserrat_40, 0);
    lv_obj_align(s_mute_label, LV_ALIGN_CENTER, 0, 52);
}

static void create_battery(lv_obj_t *screen)
{
    const lv_color_t gray = lv_color_hex(COLOR_IDLE);
    const lv_color_t background = lv_color_hex(COLOR_BATTERY_CASE);
    const lv_color_t fill = lv_color_hex(COLOR_BATTERY_FILL);
    icon_rect(screen, 6, 15, 30, -153, 2, gray);
    lv_obj_t *gauge = icon_rect(screen, 56, 29, 0, -153, 5, background);
    lv_obj_set_style_border_width(gauge, 2, 0);
    lv_obj_set_style_border_color(gauge, gray, 0);
    lv_obj_set_style_pad_all(gauge, 0, 0);

    s_battery_fill = create_bar(gauge, 50, 23, 3, background, fill);
    lv_obj_center(s_battery_fill);
    // Outline the number so it stays legible when the charging fill passes behind it.
    static const lv_point_t text_offsets[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {0, 0}};
    for (size_t i = 0; i < sizeof(text_offsets) / sizeof(text_offsets[0]); ++i) {
        lv_obj_t *label = lv_label_create(gauge);
        lv_obj_set_clickable(label, false);
        lv_obj_set_style_text_color(label, i == 4 ? lv_color_white() : background, 0);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, text_offsets[i].x, text_offsets[i].y);
        s_battery_numbers[i] = label;
    }

    s_battery_slash = rotate_icon_rect(screen, 68, 3, 0, -153, -310, gray);
    s_battery_bolt = lv_label_create(screen);
    lv_obj_set_clickable(s_battery_bolt, false);
    lv_label_set_text_static(s_battery_bolt, LV_SYMBOL_CHARGE);
    lv_obj_set_style_text_color(s_battery_bolt, lv_color_hex(COLOR_STREAMING), 0);
    lv_obj_set_style_text_font(s_battery_bolt, &lv_font_montserrat_28, 0);
    lv_obj_align(s_battery_bolt, LV_ALIGN_CENTER, 47, -153);
}

void ui_start(void)
{
    lv_display_t *display = bsp_display_start();
    if (!display) {
        ESP_LOGE(TAG, "Display initialization failed");
        return;
    }
    if (bsp_display_lock(1000) != ESP_OK) {
        ESP_LOGE(TAG, "Display lock timed out");
        return;
    }
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_clickable(screen, true);
    lv_obj_add_event_cb(screen, no_host_tap_event, LV_EVENT_SHORT_CLICKED, NULL);

    s_main_screen = lv_obj_create(screen);
    lv_obj_remove_style_all(s_main_screen);
    lv_obj_set_clickable(s_main_screen, false);
    lv_obj_set_scrollable(s_main_screen, false);
    lv_obj_set_size(s_main_screen, LV_PCT(100), LV_PCT(100));
    create_battery(s_main_screen);
    create_mic_button(s_main_screen);
    s_meter = create_bar(s_main_screen, METER_WIDTH, 8, LV_RADIUS_CIRCLE,
                         lv_color_hex(COLOR_METER_TRACK), lv_color_hex(COLOR_STREAMING));
    lv_bar_set_range(s_meter, 0, METER_WIDTH);
    lv_obj_align(s_meter, LV_ALIGN_TOP_MID, 0, 373);
    s_no_host = create_no_host_message(screen);
#if CONFIG_VOXORB_USB_CDC_LOG
    s_debug_pointer = lv_indev_create();
    if (s_debug_pointer) {
        lv_indev_set_type(s_debug_pointer, LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(s_debug_pointer, display);
        lv_indev_set_read_cb(s_debug_pointer, read_debug_pointer);
        lv_indev_set_mode(s_debug_pointer, LV_INDEV_MODE_EVENT);
    }
#endif
    update_screen();
    // Let the BSP's LVGL task render the first frame before raising brightness.
    if (!lv_display_add_event_cb(display, light_first_frame, LV_EVENT_REFR_READY, NULL)) {
        ESP_LOGE(TAG, "Failed to register first-frame callback");
    }
    lv_obj_invalidate(screen);
    if (!lv_timer_create(refresh_screen, 20, NULL)) {
        ESP_LOGE(TAG, "UI timer failed to start");
    }
    bsp_display_unlock();
    battery_start();
}
