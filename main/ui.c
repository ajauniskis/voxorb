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
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "voxorb_ui";

// The host pulls audio every 10 ms while streaming, so 500 ms without a pull means it stopped.
#define STREAM_TIMEOUT_US (500 * 1000)
#define COLOR_IDLE 0x606060
#define COLOR_STREAMING 0x00C853
#define COLOR_MUTED 0xD32F2F

// The bundled Montserrat font has no microphone glyph, so the icon is drawn from LVGL objects.
// Index 0 is the capsule, 1 the cradle arc, 2 the stem, and 3 the base.
#define MIC_PARTS 4
static _Atomic int64_t s_last_pull_us;
static lv_obj_t *s_mic[MIC_PARTS];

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

static void ui_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (bsp_display_lock(100) == ESP_OK) {
            update_mic_color();
            bsp_display_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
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
    audio_capture_set_muted(!audio_capture_is_muted());
}

// Offsets are from the screen center.
static lv_obj_t *mic_rect(lv_obj_t *parent, lv_coord_t w, lv_coord_t h, lv_coord_t x, lv_coord_t y, lv_coord_t radius)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, w, h);
    lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(COLOR_IDLE), 0);
    lv_obj_set_style_radius(obj, radius, 0);
    return obj;
}

void ui_start(void)
{
    lv_display_t *display = bsp_display_start();
    if (!display) {
        ESP_LOGE(TAG, "Display initialization failed");
        return;
    }
    bsp_display_backlight_on();

    if (bsp_display_lock(1000) != ESP_OK) {
        ESP_LOGE(TAG, "Display lock timed out");
        return;
    }
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);

    lv_obj_t *mic_button = lv_button_create(screen);
    lv_obj_remove_style_all(mic_button);
    lv_obj_set_size(mic_button, 144, 168);
    lv_obj_align(mic_button, LV_ALIGN_CENTER, 0, -6);
    lv_obj_add_event_cb(mic_button, mute_button_event, LV_EVENT_CLICKED, NULL);

    s_mic[0] = mic_rect(mic_button, 60, 90, 0, -24, 30);
    s_mic[2] = mic_rect(mic_button, 8, 24, 0, 48, 0);
    s_mic[3] = mic_rect(mic_button, 44, 8, 0, 64, 0);

    // Lower half of a 120 px circle centered on the capsule, drawn as a thick track.
    s_mic[1] = lv_arc_create(mic_button);
    lv_obj_remove_flag(s_mic[1], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(s_mic[1], NULL, LV_PART_KNOB);
    lv_obj_remove_style(s_mic[1], NULL, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(s_mic[1], 0, 180);
    lv_obj_set_size(s_mic[1], 120, 120);
    lv_obj_align(s_mic[1], LV_ALIGN_CENTER, 0, -24);
    lv_obj_set_style_bg_opa(s_mic[1], LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_mic[1], 0, 0);
    lv_obj_set_style_arc_width(s_mic[1], 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_mic[1], lv_color_hex(COLOR_IDLE), LV_PART_MAIN);
#if CONFIG_VOXORB_USB_CDC_LOG
    s_debug_pointer = lv_indev_create();
    if (s_debug_pointer) {
        lv_indev_set_type(s_debug_pointer, LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(s_debug_pointer, display);
        lv_indev_set_read_cb(s_debug_pointer, read_debug_pointer);
        lv_indev_set_mode(s_debug_pointer, LV_INDEV_MODE_EVENT);
    }
#endif
    bsp_display_unlock();

    if (xTaskCreate(ui_task, "ui", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "UI task failed to start");
    }
}
