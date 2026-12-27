#include "settings_store.h"

#include "bsp/esp-bsp.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"

static const char *TAG = "voxorb_settings";
static bool s_panel_cleared;

// Added to the BSP by patch_bsp.cmake. Return NULL until bsp_display_start() succeeds.
esp_lcd_touch_handle_t bsp_display_touch_handle(void);
esp_lcd_panel_handle_t bsp_display_panel_handle(void);

// Panel gap (x, y) per quarter turn. The 466 px window starts at column 6 of the CO5300 frame.
// Swapping (90/270) moves that 6 px offset to y, and mirroring keeps it at 6 (6 px on the other side).
// 90 is measured on the glass; 180 and 270 follow the same rule and are still unverified.
static const struct { uint8_t x, y; } panel_gaps[] = {{6, 0}, {0, 7}, {6, 0}, {0, 6}};

// Power-on panel memory is garbage, and the 90/180/270 windows can miss a margin of the visible area.
// Clear the visible area once, in the 0 degree frame, so those margins show black instead of white.
static esp_err_t clear_panel(esp_lcd_panel_handle_t panel)
{
    static uint16_t black[466 * 8];
    esp_err_t err = bsp_display_rotation_set(BSP_DISPLAY_ROTATE_0);
    if (err == ESP_OK) {
        err = esp_lcd_panel_set_gap(panel, panel_gaps[0].x, panel_gaps[0].y);
    }
    for (int y = 0; err == ESP_OK && y < 466; y += 8) {
        err = esp_lcd_panel_draw_bitmap(panel, 0, y, 466, y + 8 < 466 ? y + 8 : 466, black);
    }
    return err;
}

void settings_store_apply_display(void)
{
    const uint8_t rotation = settings_store_rotation();
    esp_lcd_touch_handle_t touch = bsp_display_touch_handle();
    esp_lcd_panel_handle_t panel = bsp_display_panel_handle();
    if (!touch || !panel) {
        ESP_LOGE(TAG, "Display rotation unavailable");
        return;
    }
    if (!s_panel_cleared) {
        if (clear_panel(panel) != ESP_OK) {
            ESP_LOGE(TAG, "Clearing the panel failed");
            return;
        }
        s_panel_cleared = true;
    }
    if (bsp_display_rotation_set((bsp_display_rotation_t)rotation) != ESP_OK ||
        esp_lcd_panel_set_gap(panel, panel_gaps[rotation].x, panel_gaps[rotation].y) != ESP_OK) {
        ESP_LOGE(TAG, "Display rotation unavailable");
        return;
    }
    const settings_touch_flags_t flags = settings_touch_flags(rotation);
    esp_lcd_touch_set_swap_xy(touch, flags.swap_xy);
    esp_lcd_touch_set_mirror_x(touch, flags.mirror_x);
    esp_lcd_touch_set_mirror_y(touch, flags.mirror_y);
}
