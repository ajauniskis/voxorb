#include "settings_store.h"

#include "audio_capture.h"
#include "bsp/esp-bsp.h"
#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "voxorb_settings";
static const char *NAMESPACE = "voxorb";

static bool s_boot_muted;
static bool s_voice_mode;
static uint8_t s_rotation;
static uint8_t s_brightness;
static indicator_t s_indicator;
static bool s_panel_cleared;

// Added to the BSP by patch_bsp.cmake. Return NULL until bsp_display_start() succeeds.
esp_lcd_touch_handle_t bsp_display_touch_handle(void);
esp_lcd_panel_handle_t bsp_display_panel_handle(void);

// Panel gap (x, y) per quarter turn. The 466 px window starts at column 6 of the CO5300 frame.
// Swapping (90/270) moves that 6 px offset to y, and mirroring keeps it at 6 (6 px on the other side).
// 90 is measured on the glass; 180 and 270 follow the same rule and are still unverified.
static const struct { uint8_t x, y; } panel_gaps[] = {{6, 0}, {0, 7}, {6, 0}, {0, 6}};

static void save_u8(const char *key, uint8_t value)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, key, value);
        if (err == ESP_OK) {
            err = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Saving %s failed (%s)", key, esp_err_to_name(err));
    }
}

static int read_u8(nvs_handle_t handle, const char *key, uint8_t fallback)
{
    uint8_t value;
    esp_err_t err = nvs_get_u8(handle, key, &value);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return fallback;
    }
    return err == ESP_OK ? value : -1;
}

void settings_store_read_saved(int *boot_muted, int *rotation, int *voice_mode, int *brightness, int *indicator)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NAMESPACE, NVS_READONLY, &handle);
    *indicator = *boot_muted = *rotation = *voice_mode = err == ESP_ERR_NVS_NOT_FOUND ? 0 : -1;
    *brightness = err == ESP_ERR_NVS_NOT_FOUND ? SETTINGS_BRIGHTNESS_MEDIUM : -1;
    if (err == ESP_OK) {
        *boot_muted = read_u8(handle, "boot_muted", 0);
        *rotation = read_u8(handle, "rotation", 0);
        *voice_mode = read_u8(handle, "mode", 0);
        const int saved_indicator = read_u8(handle, "indicator", INDICATOR_LINE);
        *indicator = saved_indicator < 0 ? -1 : (int)settings_indicator(saved_indicator);
        const int saved_brightness = read_u8(handle, "brightness", SETTINGS_BRIGHTNESS_MEDIUM);
        *brightness = saved_brightness < 0 ? -1 : settings_brightness_preset(saved_brightness);
        nvs_close(handle);
    }
}

void settings_store_init(void)
{
    esp_err_t err = nvs_flash_init();
    // Erase only when the partition can't be used. Other errors keep the saved data.
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Erasing NVS (%s)", esp_err_to_name(err));
        if (nvs_flash_erase() == ESP_OK) {
            err = nvs_flash_init();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS unavailable (%s); using defaults", esp_err_to_name(err));
    }
    int boot_muted, rotation, voice_mode, brightness, indicator;
    settings_store_read_saved(&boot_muted, &rotation, &voice_mode, &brightness, &indicator);
    s_indicator = settings_indicator(indicator);
    s_boot_muted = boot_muted > 0;
    s_voice_mode = voice_mode > 0;
    s_rotation = rotation < 0 ? 0 : rotation & 3;
    s_brightness = settings_brightness_preset(brightness);
}

void settings_store_apply_audio_mode(void)
{
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
    // Voice starts ESP-SR. Do that after USB is up so a failed start cannot keep the board from enumerating.
    audio_capture_set_mode(s_voice_mode ? AUDIO_CAPTURE_MODE_VOICE : AUDIO_CAPTURE_MODE_RAW);
#endif
}

indicator_t settings_store_indicator(void)
{
    return s_indicator;
}

void settings_store_set_indicator(indicator_t indicator)
{
    if (s_indicator != indicator) {
        s_indicator = indicator;
        save_u8("indicator", indicator);
    }
}

bool settings_store_boot_muted(void)
{
    return s_boot_muted;
}

void settings_store_set_boot_muted(bool muted)
{
    s_boot_muted = muted;
    save_u8("boot_muted", muted);
}

bool settings_store_voice_mode(void)
{
    return s_voice_mode;
}

void settings_store_set_voice_mode(bool voice)
{
    if (s_voice_mode != voice) {
        s_voice_mode = voice;
        save_u8("mode", voice);
    }
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
    audio_capture_set_mode(voice ? AUDIO_CAPTURE_MODE_VOICE : AUDIO_CAPTURE_MODE_RAW);
#endif
}

uint8_t settings_store_rotation(void)
{
    return s_rotation;
}

void settings_store_set_rotation(uint8_t quarter_turns)
{
    s_rotation = quarter_turns & 3;
    save_u8("rotation", s_rotation);
    settings_store_apply_display();
}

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
    if (bsp_display_rotation_set((bsp_display_rotation_t)s_rotation) != ESP_OK ||
        esp_lcd_panel_set_gap(panel, panel_gaps[s_rotation].x, panel_gaps[s_rotation].y) != ESP_OK) {
        ESP_LOGE(TAG, "Display rotation unavailable");
        return;
    }
    const settings_touch_flags_t flags = settings_touch_flags(s_rotation);
    esp_lcd_touch_set_swap_xy(touch, flags.swap_xy);
    esp_lcd_touch_set_mirror_x(touch, flags.mirror_x);
    esp_lcd_touch_set_mirror_y(touch, flags.mirror_y);
}

uint8_t settings_store_brightness(void)
{
    return s_brightness;
}

void settings_store_apply_brightness(void)
{
    if (bsp_display_brightness_set(settings_brightness_percent(s_brightness)) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set display brightness");
    }
}

void settings_store_apply_dim_brightness(void)
{
    if (bsp_display_brightness_set(settings_dim_percent(s_brightness)) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to dim the display");
    }
}

void settings_store_blank_display(void)
{
    if (bsp_display_brightness_set(0) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to blank the display");
    }
}

void settings_store_set_brightness(uint8_t preset)
{
    s_brightness = settings_brightness_preset(preset);
    save_u8("brightness", s_brightness);
    settings_store_apply_brightness();
}
