#include "ui.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>

#include "bsp/esp-bsp.h"
#include "audio_capture.h"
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
#define COLOR_IDLE 0x606060
#define COLOR_STREAMING 0x00C853
#define COLOR_MUTED 0xD32F2F

// The bundled Montserrat font has no microphone glyph, so the icon is drawn from LVGL objects.
// Index 0 is the capsule, 1 the cradle arc, 2 the stem, and 3 the base.
#define MIC_PARTS 4
static _Atomic int64_t s_last_pull_us;
static lv_obj_t *s_mic[MIC_PARTS];
static lv_obj_t *s_mic_button;
static lv_obj_t *s_no_host;
static int64_t s_no_host_until_us;

void ui_note_mic_pull(void)
{
    atomic_store_explicit(&s_last_pull_us, esp_timer_get_time(), memory_order_relaxed);
}

static void update_mic_color(void)
{
    const bool streaming =
        esp_timer_get_time() - atomic_load_explicit(&s_last_pull_us, memory_order_relaxed) < STREAM_TIMEOUT_US;
    const bool muted = audio_capture_is_muted();
    const lv_color_t color = lv_color_hex(muted ? COLOR_MUTED : streaming ? COLOR_STREAMING : COLOR_IDLE);

    lv_obj_set_style_bg_color(s_mic[0], color, 0);
    lv_obj_set_style_arc_color(s_mic[1], color, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_mic[2], color, 0);
    lv_obj_set_style_bg_color(s_mic[3], color, 0);
}

static void refresh_mic_color(lv_timer_t *timer)
{
    (void)timer;
    update_mic_color();
}

static void update_host_screen_visibility(void)
{
    // A bus reset clears TinyUSB's mounted state without an unmount callback.
    const bool host_active = tud_ready();
    if (host_active) {
        s_no_host_until_us = 0;
    }
    lv_obj_set_hidden(s_mic_button, !host_active);
    lv_obj_set_hidden(s_no_host, host_active || esp_timer_get_time() >= s_no_host_until_us);
}

static void light_first_frame(lv_event_t *event)
{
    lv_display_t *display = lv_event_get_current_target(event);
    lv_display_remove_event_cb_with_user_data(display, light_first_frame, NULL);
    if (bsp_display_backlight_on() != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set display brightness");
    }
}

static void refresh_host_screen_visibility(lv_timer_t *timer)
{
    (void)timer;
    update_host_screen_visibility();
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
    update_host_screen_visibility();
    s_debug_point = (lv_point_t){x, y};
    s_debug_state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(s_debug_pointer);
    s_debug_state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(s_debug_pointer);
    update_mic_color();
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
        lv_obj_t *screen = s_mic[0] ? lv_screen_active() : NULL;
        if (screen &&
            lv_draw_buf_init(image, BSP_LCD_H_RES, BSP_LCD_V_RES, format, stride, pixels, size) == LV_RESULT_OK) {
            update_host_screen_visibility();
            update_mic_color();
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
        update_host_screen_visibility();
    }
}

// Offsets are from the parent's center.
static lv_obj_t *icon_rect(lv_obj_t *parent, lv_coord_t w, lv_coord_t h, lv_coord_t x, lv_coord_t y,
                           lv_coord_t radius, lv_color_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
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

    s_mic_button = lv_button_create(screen);
    lv_obj_remove_style_all(s_mic_button);
    lv_obj_set_size(s_mic_button, 144, 168);
    lv_obj_align(s_mic_button, LV_ALIGN_CENTER, 0, -6);
    lv_obj_add_event_cb(s_mic_button, mute_button_event, LV_EVENT_CLICKED, NULL);
    // A tap can still reach the mic button if USB went inactive during the press.
    lv_obj_add_event_cb(s_mic_button, no_host_tap_event, LV_EVENT_SHORT_CLICKED, NULL);

    const lv_color_t idle = lv_color_hex(COLOR_IDLE);
    s_mic[0] = icon_rect(s_mic_button, 60, 90, 0, -24, 30, idle);
    s_mic[2] = icon_rect(s_mic_button, 8, 24, 0, 48, 0, idle);
    s_mic[3] = icon_rect(s_mic_button, 44, 8, 0, 64, 0, idle);

    // Lower half of a 120 px circle centered on the capsule, drawn as a thick track.
    s_mic[1] = lv_arc_create(s_mic_button);
    lv_obj_set_clickable(s_mic[1], false);
    lv_obj_remove_style(s_mic[1], NULL, LV_PART_KNOB);
    lv_obj_remove_style(s_mic[1], NULL, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(s_mic[1], 0, 180);
    lv_obj_set_size(s_mic[1], 120, 120);
    lv_obj_align(s_mic[1], LV_ALIGN_CENTER, 0, -24);
    lv_obj_set_style_bg_opa(s_mic[1], LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_mic[1], 0, 0);
    lv_obj_set_style_arc_width(s_mic[1], 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_mic[1], idle, LV_PART_MAIN);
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
    update_host_screen_visibility();
    update_mic_color();
    // Let the BSP's LVGL task render the first frame before raising brightness.
    if (!lv_display_add_event_cb(display, light_first_frame, LV_EVENT_REFR_READY, NULL)) {
        ESP_LOGE(TAG, "Failed to register first-frame callback");
    }
    lv_obj_invalidate(screen);
    if (!lv_timer_create(refresh_host_screen_visibility, 20, NULL) ||
        !lv_timer_create(refresh_mic_color, 200, NULL)) {
        ESP_LOGE(TAG, "UI timers failed to start");
    }
    bsp_display_unlock();
}
