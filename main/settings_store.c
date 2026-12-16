#include "settings_store.h"

#include "bsp/esp-bsp.h"
#include "esp_err.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "voxorb_settings";
static const char *NAMESPACE = "voxorb";

static bool s_boot_muted;
static uint8_t s_rotation;

// Added to the BSP by patch_bsp.cmake. Returns NULL until bsp_display_start() succeeds.
esp_lcd_touch_handle_t bsp_display_touch_handle(void);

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

static uint8_t load_u8(const char *key, uint8_t fallback)
{
    uint8_t value = fallback;
    nvs_handle_t handle;
    if (nvs_open(NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, key, &value); // Missing on first boot, so the fallback stays.
        nvs_close(handle);
    }
    return value;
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
    s_boot_muted = load_u8("boot_muted", 0) != 0;
    s_rotation = load_u8("rotation", 0) & 3;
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

void settings_store_apply_display(void)
{
    esp_lcd_touch_handle_t touch = bsp_display_touch_handle();
    if (!touch || bsp_display_rotation_set((bsp_display_rotation_t)s_rotation) != ESP_OK) {
        ESP_LOGE(TAG, "Display rotation unavailable");
        return;
    }
    const settings_touch_flags_t flags = settings_touch_flags(s_rotation);
    esp_lcd_touch_set_swap_xy(touch, flags.swap_xy);
    esp_lcd_touch_set_mirror_x(touch, flags.mirror_x);
    esp_lcd_touch_set_mirror_y(touch, flags.mirror_y);
}
