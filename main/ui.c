#include "ui.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "audio_capture.h"
#include "battery.h"
#include "battery_gauge.h"
#include "bsp/esp-bsp.h"
#if CONFIG_VOXORB_USB_CDC_LOG
#include "esp_heap_caps.h"
#endif
#include "esp_log.h"
#include "esp_timer.h"
#include "mic_mute.h"
#include "screen_policy.h"
#include "settings.h"
#include "settings_store.h"
#include "tusb.h"
#include "usb/usb_host.h"

static const char *TAG = "voxorb_ui";

#define METER_WIDTH 218
#define COLOR_IDLE 0xA4ADA8
#define COLOR_STREAMING 0x55E994
#define COLOR_MUTED 0xFF666D
#define COLOR_BATTERY_CASE 0x101311
#define COLOR_BATTERY_FILL 0x626C67
#define COLOR_METER_TRACK 0x262E29

static const lv_point_t battery_text_offsets[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {0, 0}};
static lv_obj_t *s_main_screen;
static lv_obj_t *s_mic_capsule;
static lv_obj_t *s_mic_cradle;
static lv_obj_t *s_mic_stem;
static lv_obj_t *s_mic_base;
static lv_obj_t *s_mic_slash;
static lv_obj_t *s_stream_wave_left;
static lv_obj_t *s_stream_wave_right;
static lv_obj_t *s_waiting_for_host;
static lv_obj_t *s_meter;
static lv_obj_t *s_visualizer;
static uint8_t s_levels[16];
static int s_phase;
static lv_obj_t *s_battery_case;
static lv_obj_t *s_battery_nub;
static lv_obj_t *s_battery_fill;
static lv_obj_t *s_battery_slash;
static lv_obj_t *s_battery_bolt;
static lv_obj_t *s_audio_mode;
static lv_obj_t *s_battery_numbers[sizeof(battery_text_offsets) / sizeof(battery_text_offsets[0])];
static lv_obj_t *s_no_host;
static screen_policy_t s_policy;
static boot_screen_t s_boot;
static _Atomic boot_result_t s_boot_result;
static lv_obj_t *s_boot_bars;
static int64_t s_boot_frame_us;
static lv_obj_t *s_mic_button;
#if CONFIG_VOXORB_USB_CDC_LOG
static atomic_bool s_display_ready;
static screen_t s_rendered_screen;
static bool s_panel_dimmed;
static const char *s_displayed_mic_mode;
#endif

static void update_mic(bool muted, bool streaming)
{
    const uint32_t state_color = muted ? COLOR_MUTED : streaming ? COLOR_STREAMING : COLOR_IDLE;
    static uint32_t last_color;
    static int last_muted = -1;
    static int last_streaming = -1;
    if (state_color != last_color) {
        const lv_color_t color = lv_color_hex(state_color);
        lv_obj_set_style_bg_color(s_mic_capsule, color, 0);
        lv_obj_set_style_arc_color(s_mic_cradle, color, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_mic_stem, color, 0);
        lv_obj_set_style_bg_color(s_mic_base, color, 0);
        lv_obj_set_style_arc_color(s_stream_wave_left, color, LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_stream_wave_right, color, LV_PART_MAIN);
        last_color = state_color;
    }
    if (muted != last_muted || streaming != last_streaming) {
        lv_obj_set_hidden(s_mic_slash, !muted);
        lv_obj_set_hidden(s_stream_wave_left, !streaming);
        lv_obj_set_hidden(s_stream_wave_right, !streaming);
#if CONFIG_VOXORB_USB_CDC_LOG
        s_displayed_mic_mode = muted ? "muted" : streaming ? "streaming" : "idle";
#endif
        last_muted = muted;
        last_streaming = streaming;
    }
}

static void draw_visualizer(lv_event_t *event)
{
    lv_area_t area;
    lv_obj_get_coords(s_visualizer, &area);
    lv_layer_t *layer = lv_event_get_layer(event);
    const int y = area.y1 + 34;
    lv_draw_line_dsc_t stroke;
    lv_draw_line_dsc_init(&stroke);
    stroke.round_start = stroke.round_end = true;
    if (settings_store_indicator() == INDICATOR_BARS) {
        stroke.width = 8;
        for (size_t i = 0; i < sizeof(s_levels); i++) {
            const int x = area.x1 + 4 + 14 * i;
            const int half = 1 + 27 * s_levels[i] / METER_WIDTH;
            stroke.color = lv_color_hex(s_levels[i] ? COLOR_STREAMING : COLOR_METER_TRACK);
            stroke.p1 = (lv_point_precise_t){x, y - half};
            stroke.p2 = (lv_point_precise_t){x, y + half};
            lv_draw_line(layer, &stroke);
        }
        return;
    }

    // Four cycles with tapered ends. The same peak drives all three styles.
    const int level = lv_bar_get_value(s_meter);
    lv_point_precise_t points[61];
    for (int i = 0; i <= 60; i++) {
        const int amplitude = 31 * level * lv_trigo_sin(i * 3) / (METER_WIDTH * LV_TRIGO_SIN_MAX);
        points[i].x = area.x1 + 3 + i * (METER_WIDTH - 6) / 60;
        points[i].y = y - amplitude * lv_trigo_sin(i * 24 + s_phase) / LV_TRIGO_SIN_MAX;
    }
    stroke.points = points;
    stroke.point_cnt = 61;
    stroke.width = 5;
    stroke.color = lv_color_hex(level ? COLOR_STREAMING : COLOR_METER_TRACK);
    lv_draw_line(layer, &stroke);
}

static void update_meter(screen_view_t view)
{
    static indicator_t previous = INDICATOR_COUNT;
    const indicator_t style = settings_store_indicator();
    if (style != previous) {
        lv_obj_set_hidden(s_meter, style != INDICATOR_LINE);
        lv_obj_set_hidden(s_visualizer, style == INDICATOR_LINE);
        lv_obj_invalidate(s_visualizer);
        previous = style;
    }
    static bool has_samples;
    if (view.clear_meter && has_samples) {
        memset(s_levels, 0, sizeof(s_levels));
        lv_bar_set_value(s_meter, 0, LV_ANIM_OFF);
        lv_obj_invalidate(s_visualizer);
        has_samples = false;
    }
    if (!view.show_meter) {
        return;
    }

    has_samples = true;
    // A peak of 130 is just below -48 dBFS for signed 16-bit PCM.
    const int width = view.peak <= 130 ? 0 :
        (int)ceilf(METER_WIDTH * (1.0f + 20.0f / 48.0f * log10f(view.peak / 32768.0f)));
    lv_bar_set_value(s_meter, width, LV_ANIM_OFF);
    memmove(s_levels, s_levels + 1, sizeof(s_levels) - 1);
    s_levels[sizeof(s_levels) - 1] = width;
    s_phase = (s_phase + 32) % 360;
    if (style != INDICATOR_LINE) {
        lv_obj_invalidate(s_visualizer);
    }
}

static void update_battery(bool force, bool visible, int64_t now_us)
{
    static battery_status_t previous = { .percent = INT8_MIN };
    static battery_absent_icon_t absent_icon;
    static char text[4];
    const battery_status_t status = battery_status();
    const battery_gauge_view_t gauge = battery_gauge_refresh(&absent_icon, status, now_us, visible);
    // Hide the empty case with the slash. The widgets stay in place.
    lv_obj_set_hidden(s_battery_case, !gauge.show_case);
    lv_obj_set_hidden(s_battery_nub, !gauge.show_case);
    lv_obj_set_hidden(s_battery_slash, !gauge.show_slash);
    lv_obj_set_hidden(s_battery_bolt, !gauge.show_bolt);
    if (!force && status.percent == previous.percent && status.charging == previous.charging &&
        status.present == previous.present) {
        return;
    }

    const bool charging = battery_status_charging(status);
    lv_bar_set_value(s_battery_fill, gauge.has_percent ? status.percent : 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_battery_fill,
                              lv_color_hex(charging && gauge.has_percent ? COLOR_STREAMING : COLOR_BATTERY_FILL),
                              LV_PART_INDICATOR);
    if (gauge.has_percent) {
        snprintf(text, sizeof(text), "%u", (unsigned)(uint8_t)status.percent);
    }
    const char *label = gauge.has_percent ? text : gauge.absent ? "" : "?";
    for (size_t i = 0; i < sizeof(s_battery_numbers) / sizeof(s_battery_numbers[0]); ++i) {
        lv_label_set_text_static(s_battery_numbers[i], label);
    }
    previous = status;
}

static void apply_panel_action(screen_panel_action_t action)
{
    if (action == SCREEN_PANEL_UNCHANGED) {
        return;
    }
    const uint8_t preset = settings_store_brightness();
    const int percent = action == SCREEN_PANEL_BLANK ? 0 :
                        action == SCREEN_PANEL_DIMMED ? settings_dim_percent(preset) :
                        settings_brightness_percent(preset);
    if (bsp_display_brightness_set(percent) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set display brightness to %d%%", percent);
    }
}

static void update_screen(void)
{
    const bool revealing = s_boot_bars && s_boot.result == BOOT_READY && lv_obj_is_hidden(s_boot_bars);
    if (s_boot_bars && !revealing) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    lv_display_t *display = lv_obj_get_display(s_main_screen);
    lv_indev_t *touch = bsp_display_get_input_dev();
    const screen_observation_t observation = {
        .now_us = now,
        .host_ready = usb_host_ready(),
        .touch_down = touch && lv_indev_get_state(touch) == LV_INDEV_STATE_PRESSED,
        .activity_age_ms = lv_display_get_inactive_time(display),
        .brightness = settings_store_brightness(),
        .meter = audio_capture_meter(now),
    };
    // Preview the destination during the fade without advancing either visible-time clock.
    const screen_view_t view = revealing ? (screen_view_t){
        .screen = observation.host_ready ? SCREEN_MICROPHONE : SCREEN_NO_HOST,
        .streaming = observation.host_ready && observation.meter.streaming,
        .panel_action = SCREEN_PANEL_UNCHANGED,
    } : screen_policy_refresh(&s_policy, observation);
#if CONFIG_VOXORB_USB_CDC_LOG
    s_rendered_screen = view.screen;
    s_panel_dimmed = view.dimmed;
#endif
    apply_panel_action(view.panel_action);
    settings_page_set_visible(view.screen == SCREEN_SETTINGS);
    lv_obj_set_hidden(s_main_screen, view.screen != SCREEN_MICROPHONE && view.screen != SCREEN_SETTINGS);
    lv_obj_set_hidden(s_no_host, view.screen != SCREEN_NO_HOST);
    lv_obj_set_hidden(s_waiting_for_host, !mic_mute_is_waiting());
    update_mic(observation.meter.muted, view.streaming);
    update_meter(view);
    if (view.refresh_battery) {
        battery_request_refresh();
    }
    update_battery(view.refresh_battery, !revealing && view.screen == SCREEN_MICROPHONE, now);
    lv_label_set_text_static(s_audio_mode,
                             audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE ? "Voice" : "Raw");
}

static void light_first_frame(lv_event_t *event)
{
    lv_display_t *display = lv_event_get_current_target(event);
    lv_display_remove_event_cb_with_user_data(display, light_first_frame, NULL);
    s_boot.started_us = esp_timer_get_time();
    s_policy.panel_level = SCREEN_PANEL_SELECTED;
    apply_panel_action(screen_policy_first_frame(&s_policy));
}

static void toggle_settings(void)
{
    if (screen_policy_power(&s_policy, esp_timer_get_time(), usb_host_ready())) {
        lv_display_trigger_activity(lv_obj_get_display(s_main_screen));
    }
}

void ui_boot_finish(boot_result_t result)
{
    // app_main publishes startup status without waiting on the display task.
    atomic_store(&s_boot_result, result);
}

static float ease(float x)
{
    return x <= 0 ? 0 : x >= 1 ? 1 : x * x * (3 - 2 * x);
}

static void draw_boot_bars(lv_event_t *event)
{
    // Signature D from prototype/boot-bars (6e3a879). Each bar has two offset pulses.
    static const uint8_t primary[] = {9, 36, 21, 62, 102, 50, 17, 32, 8};
    static const uint8_t echo[] = {5, 16, 6, 34, 8, 40, 9, 18, 4};
    // A redraw can span several SPI strips. Sample time once for the whole frame.
    const int64_t elapsed = s_boot_frame_us ? s_boot_frame_us - s_boot.started_us : 0;
    const int64_t exit = s_boot.exit_us ? s_boot_frame_us - s_boot.exit_us : 0;
    const float scale = ease(elapsed / 150000.f) * (1 - ease(exit / 110000.f));
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.width = 17;
    line.round_start = line.round_end = true;
    line.color = lv_color_white();
    line.opa = LV_OPA_COVER * (1 - ease((exit - 90000) / 70000.f));
    lv_area_t area;
    lv_obj_get_coords(s_boot_bars, &area);
    lv_layer_t *layer = lv_event_get_layer(event);
    for (int i = 0; i < 9; ++i) {
        const float beat = elapsed / 1480000.f - .065f * (i - 2);
        const float a = .5f - .5f * cosf(6.2831853f * beat);
        const float b = .5f + .5f * cosf(6.2831853f * (beat - .89f));
        const float height = primary[i] * (.37f + .63f * a * a) + echo[i] * b * b * b * b * b;
        const int half = (int)(height * scale * .5f + .5f);
        const int x = area.x1 + 9 + 28 * i;
        const int y = area.y1 + 70;
        line.p1 = (lv_point_precise_t){x, y - half};
        // LVGL skips zero-length lines. Keep a rounded dot at either endpoint.
        line.p2 = (lv_point_precise_t){x, y + (half ? half : 1)};
        lv_draw_line(layer, &line);
    }
}

static void refresh_boot(lv_timer_t *timer)
{
    if (!s_policy.first_frame_ready) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    s_boot_frame_us = now;
    const boot_result_t result = boot_screen_step(&s_boot, now, atomic_load(&s_boot_result));
    if (result == BOOT_PENDING) {
        if (s_boot.result == BOOT_READY && now - s_boot.exit_us >= BOOT_BARS_OUT_US) {
            lv_obj_set_hidden(s_boot_bars, true);
            const float progress = (now - s_boot.exit_us - BOOT_BARS_OUT_US) / 80000.f;
            // Keep the black background opaque so every reused strip is fully repainted.
            const lv_opa_t opacity = LV_OPA_COVER * ease(progress);
            lv_obj_set_style_opa(s_main_screen, opacity, 0);
            lv_obj_set_style_opa(s_no_host, opacity, 0);
            update_screen();
        } else {
            lv_obj_invalidate(s_boot_bars);
        }
        return;
    }
    lv_obj_set_hidden(s_boot_bars, true);
    lv_obj_t *screen = lv_screen_active();
    if (result != BOOT_READY) {
        const char *error = result == BOOT_USB_ERROR ? "USB error" :
                       result == BOOT_MIC_ERROR ? "Microphone error" : "Startup timed out";
        lv_obj_t *label = lv_label_create(screen);
        lv_label_set_text_fmt(label, LV_SYMBOL_WARNING "\n%s", error);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
        lv_obj_center(label);
        lv_timer_pause(timer);
        return;
    }
    lv_obj_delete(s_boot_bars);
    s_boot_bars = NULL;
    lv_obj_set_style_opa(s_main_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(s_no_host, LV_OPA_COVER, 0);
    lv_obj_set_clickable(s_mic_button, true);
    lv_obj_set_clickable(screen, true);
    screen_policy_boot_complete(&s_policy, now);
    update_screen();
}

static void refresh_screen(lv_timer_t *timer)
{
    const bool power = battery_power_key_pressed();
    if (s_boot_bars) {
        refresh_boot(timer);
        return;
    }
    if (power) {
        toggle_settings();
    }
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

bool ui_debug_get_state(ui_debug_state_t *state)
{
    // With no screen, no UI callbacks can change the settings.
    const bool ready = atomic_load(&s_display_ready);
    if (ready && bsp_display_lock(100) != ESP_OK) {
        return false;
    }

    *state = (ui_debug_state_t){
        .boot_muted = settings_store_boot_muted(),
        .rotation = settings_store_rotation(),
    };
    settings_store_read_saved(&state->saved_boot_muted, &state->saved_rotation, &state->saved_voice_mode,
                              &state->saved_brightness, &state->saved_indicator);
    state->indicator = settings_store_indicator();
    state->brightness = settings_store_brightness();
    state->voice_mode = audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE;
    if (ready) {
        if (s_boot_bars) {
            state->active_screen = s_boot.result > BOOT_READY ? "boot_error" : "boot";
        } else if (s_rendered_screen == SCREEN_SETTINGS) {
            state->active_screen = "settings";
        } else if (s_rendered_screen == SCREEN_MICROPHONE) {
            state->active_screen = "microphone";
            state->mic_mode = s_displayed_mic_mode;
            state->streaming_cue = !lv_obj_is_hidden(s_stream_wave_left);
            state->dimmed = s_panel_dimmed;
            state->meter_width = lv_bar_get_value(s_meter);
            state->waiting_for_host_mute = !lv_obj_is_hidden(s_waiting_for_host);
            snprintf(state->battery_label, sizeof(state->battery_label), "%s",
                     lv_label_get_text(s_battery_numbers[0]));
            state->battery_absent = !lv_obj_is_hidden(s_battery_slash);
            state->battery_charging = !lv_obj_is_hidden(s_battery_bolt);
        } else {
            state->active_screen = s_rendered_screen == SCREEN_NO_HOST ? "no_host" : "blank";
        }
        bsp_display_unlock();
    }
    return true;
}

bool ui_debug_power_press(void)
{
    if (!atomic_load(&s_display_ready) || bsp_display_lock(100) != ESP_OK) {
        return false;
    }
    if (s_boot_bars) {
        bsp_display_unlock();
        return false;
    }
    toggle_settings();
    update_screen();
    bsp_display_unlock();
    return true;
}

bool ui_debug_tap(int x, int y)
{
    if (!atomic_load(&s_display_ready) || x < 0 || x >= BSP_LCD_H_RES || y < 0 || y >= BSP_LCD_V_RES ||
        bsp_display_lock(100) != ESP_OK) {
        return false;
    }

    if (s_boot_bars || !s_debug_pointer) {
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
    if (!atomic_load(&s_display_ready)) {
        return false;
    }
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
    if (screen_policy_can_mute(&s_policy)) {
        mic_mute_toggle();
    }
}

static void screen_tap_event(lv_event_t *event)
{
    (void)event;
    screen_policy_tap(&s_policy, esp_timer_get_time(), usb_host_ready());
    update_screen();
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

static lv_obj_t *create_stream_wave(lv_obj_t *parent, lv_coord_t x, int angle, lv_color_t color)
{
    lv_obj_t *wave = lv_arc_create(parent);
    lv_obj_remove_style_all(wave);
    lv_obj_set_clickable(wave, false);
    lv_obj_set_scrollable(wave, false);
    // Keep both ends inside 0..360 so the arc does not depend on wraparound.
    lv_arc_set_bg_angles(wave, 120, 240);
    lv_obj_set_size(wave, 38, 38);
    lv_obj_align(wave, LV_ALIGN_CENTER, x, -27);
    lv_obj_set_style_arc_width(wave, 7, LV_PART_MAIN);
    lv_obj_set_style_arc_color(wave, color, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(wave, true, LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_x(wave, 19, 0);
    lv_obj_set_style_transform_pivot_y(wave, 19, 0);
    lv_obj_set_style_transform_rotation(wave, angle, 0);
    lv_obj_set_hidden(wave, true);
    return wave;
}

static void create_mic_button(lv_obj_t *screen)
{
    lv_obj_t *button = lv_button_create(screen);
    s_mic_button = button;
    lv_obj_set_clickable(button, false);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, 288, 244);
    lv_obj_center(button);
    lv_obj_add_event_cb(button, mute_button_event, LV_EVENT_CLICKED, NULL);
    // A tap can still reach the mic button if USB went inactive during the press.
    lv_obj_add_event_cb(button, screen_tap_event, LV_EVENT_SHORT_CLICKED, NULL);

    const lv_color_t idle = lv_color_hex(COLOR_IDLE);
    s_mic_capsule = icon_rect(button, 46, 87, 0, -27, LV_RADIUS_CIRCLE, idle);
    s_mic_stem = icon_rect(button, 9, 30, 0, 48, 0, idle);
    s_mic_base = icon_rect(button, 46, 9, 0, 65, LV_RADIUS_CIRCLE, idle);

    s_mic_cradle = lv_arc_create(button);
    lv_obj_remove_style_all(s_mic_cradle);
    lv_obj_set_clickable(s_mic_cradle, false);
    lv_obj_set_scrollable(s_mic_cradle, false);
    lv_arc_set_bg_angles(s_mic_cradle, 0, 180);
    lv_obj_set_size(s_mic_cradle, 100, 100);
    lv_obj_align(s_mic_cradle, LV_ALIGN_CENTER, 0, -8);
    lv_obj_set_style_arc_width(s_mic_cradle, 7, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_mic_cradle, idle, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_mic_cradle, true, LV_PART_MAIN);

    s_mic_slash = rotate_icon_rect(button, 141, 18, 0, -3, 450, lv_color_black());
    rotate_icon_rect(s_mic_slash, 141, 11, 0, 3, 0, lv_color_hex(COLOR_MUTED));
    // Visible waves mark streaming even when the mute slash is showing.
    s_stream_wave_left = create_stream_wave(button, -70, 0, idle);
    s_stream_wave_right = create_stream_wave(button, 70, 1800, idle);
}

static void create_status_row(lv_obj_t *screen)
{
    const lv_color_t gray = lv_color_hex(COLOR_IDLE);
    const lv_color_t background = lv_color_hex(COLOR_BATTERY_CASE);
    const lv_color_t fill = lv_color_hex(COLOR_BATTERY_FILL);
    const int row_y = -153;
    // Case stays on the screen midline. Nub, slash, percent, and bolt keep their offsets from it.
    const int battery_x = 0;
    s_battery_nub = icon_rect(screen, 7, 17, battery_x + 33, row_y, 2, gray);
    s_battery_case = icon_rect(screen, 62, 32, battery_x, row_y, 5, background);
    lv_obj_set_style_border_width(s_battery_case, 2, 0);
    lv_obj_set_style_border_color(s_battery_case, gray, 0);
    lv_obj_set_style_pad_all(s_battery_case, 0, 0);

    s_battery_fill = create_bar(s_battery_case, 56, 26, 3, background, fill);
    lv_obj_center(s_battery_fill);
    // Outline the number so it stays legible when the charging fill passes behind it.
    for (size_t i = 0; i < sizeof(s_battery_numbers) / sizeof(s_battery_numbers[0]); ++i) {
        const lv_point_t offset = battery_text_offsets[i];
        lv_obj_t *label = lv_label_create(s_battery_case);
        lv_obj_set_clickable(label, false);
        lv_obj_set_style_text_color(label, offset.x == 0 && offset.y == 0 ? lv_color_white() : background, 0);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, offset.x, offset.y);
        s_battery_numbers[i] = label;
    }

    s_battery_slash = rotate_icon_rect(screen, 75, 3, battery_x, row_y, -310, gray);
    s_battery_bolt = lv_label_create(screen);
    lv_obj_set_clickable(s_battery_bolt, false);
    lv_label_set_text_static(s_battery_bolt, LV_SYMBOL_CHARGE);
    lv_obj_set_style_text_color(s_battery_bolt, lv_color_hex(COLOR_STREAMING), 0);
    lv_obj_set_style_text_font(s_battery_bolt, &lv_font_montserrat_28, 0);
    lv_obj_align(s_battery_bolt, LV_ALIGN_CENTER, battery_x + 52, row_y);

    s_audio_mode = lv_label_create(screen);
    lv_obj_set_clickable(s_audio_mode, false);
    lv_label_set_text_static(s_audio_mode, "Raw");
    lv_obj_set_style_text_color(s_audio_mode, gray, 0);
    lv_obj_set_style_text_font(s_audio_mode, &lv_font_montserrat_24, 0);
    // Centered under the level indicator. Battery hide does not move this label.
    lv_obj_align(s_audio_mode, LV_ALIGN_CENTER, 0, 174);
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
    settings_store_apply_display();
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_clickable(screen, false);
    lv_obj_add_event_cb(screen, screen_tap_event, LV_EVENT_SHORT_CLICKED, NULL);

    s_main_screen = lv_obj_create(screen);
    lv_obj_remove_style_all(s_main_screen);
    lv_obj_set_clickable(s_main_screen, false);
    lv_obj_set_scrollable(s_main_screen, false);
    lv_obj_set_size(s_main_screen, LV_PCT(100), LV_PCT(100));
    create_status_row(s_main_screen);
    create_mic_button(s_main_screen);
    settings_page_create(screen);
    s_waiting_for_host = lv_label_create(s_main_screen);
    lv_label_set_text_static(s_waiting_for_host, "Waiting for host mute");
    lv_obj_set_style_text_color(s_waiting_for_host, lv_color_hex(COLOR_IDLE), 0);
    lv_obj_set_style_text_font(s_waiting_for_host, &lv_font_montserrat_18, 0);
    lv_obj_align(s_waiting_for_host, LV_ALIGN_TOP_MID, 0, 318);
    s_meter = create_bar(s_main_screen, METER_WIDTH, 10, LV_RADIUS_CIRCLE,
                         lv_color_hex(COLOR_METER_TRACK), lv_color_hex(COLOR_STREAMING));
    lv_bar_set_range(s_meter, 0, METER_WIDTH);
    lv_obj_align(s_meter, LV_ALIGN_TOP_MID, 0, 372);
    s_visualizer = lv_obj_create(s_main_screen);
    lv_obj_remove_style_all(s_visualizer);
    lv_obj_set_clickable(s_visualizer, false);
    lv_obj_set_scrollable(s_visualizer, false);
    lv_obj_set_size(s_visualizer, METER_WIDTH, 68);
    lv_obj_align(s_visualizer, LV_ALIGN_TOP_MID, 0, 343);
    lv_obj_add_event_cb(s_visualizer, draw_visualizer, LV_EVENT_DRAW_MAIN, NULL);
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
    lv_obj_set_hidden(s_main_screen, true);
    lv_obj_set_hidden(s_no_host, true);
    s_boot_bars = lv_obj_create(screen);
    lv_obj_remove_style_all(s_boot_bars);
    lv_obj_set_clickable(s_boot_bars, false);
    lv_obj_set_scrollable(s_boot_bars, false);
    lv_obj_set_size(s_boot_bars, 242, 140);
    lv_obj_center(s_boot_bars);
    lv_obj_add_event_cb(s_boot_bars, draw_boot_bars, LV_EVENT_DRAW_MAIN, NULL);
    // Let the BSP's LVGL task render the first frame before raising brightness.
    if (!lv_display_add_event_cb(display, light_first_frame, LV_EVENT_REFR_READY, NULL)) {
        ESP_LOGE(TAG, "Failed to register first-frame callback");
    }
    lv_obj_invalidate(screen);
    if (!lv_timer_create(refresh_screen, 20, NULL)) {
        ESP_LOGE(TAG, "UI timer failed to start");
    }
#if CONFIG_VOXORB_USB_CDC_LOG
    atomic_store(&s_display_ready, true);
#endif
    bsp_display_unlock();
    battery_start();
}
