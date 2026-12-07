#include "ui.h"

#include <stdatomic.h>
#include <stdint.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "voxorb_ui";

// The host pulls audio every 10 ms while streaming, so 500 ms without a pull means it stopped.
#define STREAM_TIMEOUT_US (500 * 1000)
#define COLOR_IDLE 0x606060
#define COLOR_STREAMING 0x00C853

// The bundled Montserrat font has no microphone glyph, so the icon is drawn from LVGL objects.
// Index 0 is the capsule, 1 the cradle arc, 2 the stem, and 3 the base.
#define MIC_PARTS 4
static _Atomic int64_t s_last_pull_us;
static lv_obj_t *s_mic[MIC_PARTS];

void ui_note_mic_pull(void)
{
    atomic_store_explicit(&s_last_pull_us, esp_timer_get_time(), memory_order_relaxed);
}

static void ui_task(void *arg)
{
    (void)arg;
    for (;;) {
        const bool streaming =
            esp_timer_get_time() - atomic_load_explicit(&s_last_pull_us, memory_order_relaxed) < STREAM_TIMEOUT_US;
        const lv_color_t color = lv_color_hex(streaming ? COLOR_STREAMING : COLOR_IDLE);
        if (bsp_display_lock(100) == ESP_OK) {
            lv_obj_set_style_bg_color(s_mic[0], color, 0);
            lv_obj_set_style_arc_color(s_mic[1], color, LV_PART_MAIN);
            lv_obj_set_style_bg_color(s_mic[2], color, 0);
            lv_obj_set_style_bg_color(s_mic[3], color, 0);
            bsp_display_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

// Offsets are from the screen center.
static lv_obj_t *mic_rect(lv_obj_t *screen, lv_coord_t w, lv_coord_t h, lv_coord_t x, lv_coord_t y, lv_coord_t radius)
{
    lv_obj_t *obj = lv_obj_create(screen);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, w, h);
    lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(COLOR_IDLE), 0);
    lv_obj_set_style_radius(obj, radius, 0);
    return obj;
}

void ui_start(void)
{
    if (!bsp_display_start()) {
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

    s_mic[0] = mic_rect(screen, 60, 90, 0, -30, 30);
    s_mic[2] = mic_rect(screen, 8, 24, 0, 42, 0);
    s_mic[3] = mic_rect(screen, 44, 8, 0, 58, 0);

    // Lower half of a 120 px circle centered on the capsule, drawn as a thick track.
    s_mic[1] = lv_arc_create(screen);
    lv_obj_remove_style(s_mic[1], NULL, LV_PART_KNOB);
    lv_obj_remove_style(s_mic[1], NULL, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(s_mic[1], 0, 180);
    lv_obj_set_size(s_mic[1], 120, 120);
    lv_obj_align(s_mic[1], LV_ALIGN_CENTER, 0, -30);
    lv_obj_set_style_bg_opa(s_mic[1], LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_mic[1], 0, 0);
    lv_obj_set_style_arc_width(s_mic[1], 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_mic[1], lv_color_hex(COLOR_IDLE), LV_PART_MAIN);
    bsp_display_unlock();

    if (xTaskCreate(ui_task, "ui", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "UI task failed to start");
    }
}
