#include "settings_store.h"

#include <stdatomic.h>

#include "audio_capture.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "voxorb_settings";
static const char *NAMESPACE = "voxorb";

// USB mount reads this while the Settings screen can change it.
static atomic_bool s_boot_muted;
static bool s_voice_mode;
static uint8_t s_rotation;
static uint8_t s_brightness;
static indicator_t s_indicator;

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

const settings_values_t SETTINGS_UNAVAILABLE = {
    .boot_muted = -1, .rotation = -1, .voice_mode = -1, .brightness = -1, .indicator = -1,
};

static settings_values_t read_saved(void)
{
    const settings_values_t defaults = {
        .brightness = SETTINGS_BRIGHTNESS_MEDIUM, .indicator = INDICATOR_LINE,
    };
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err == ESP_ERR_NVS_NOT_FOUND ? defaults : SETTINGS_UNAVAILABLE;
    }
    settings_values_t saved = {
        .boot_muted = read_u8(handle, "boot_muted", defaults.boot_muted),
        .rotation = read_u8(handle, "rotation", defaults.rotation),
        .voice_mode = read_u8(handle, "mode", defaults.voice_mode),
        .brightness = read_u8(handle, "brightness", defaults.brightness),
        .indicator = read_u8(handle, "indicator", defaults.indicator),
    };
    nvs_close(handle);
    if (saved.rotation >= 0) {
        saved.rotation &= 3;
    }
    if (saved.brightness >= 0) {
        saved.brightness = settings_brightness_preset(saved.brightness);
    }
    if (saved.indicator >= 0) {
        saved.indicator = settings_indicator(saved.indicator);
    }
    return saved;
}

settings_snapshot_t settings_store_snapshot(void)
{
    return (settings_snapshot_t){
        .current = {
            .boot_muted = s_boot_muted,
            .rotation = s_rotation,
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
            .voice_mode = -1,
#else
            .voice_mode = audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE,
#endif
            .brightness = s_brightness,
            .indicator = s_indicator,
        },
        .saved = read_saved(),
    };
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
    const settings_values_t saved = read_saved();
    s_indicator = saved.indicator < 0 ? INDICATOR_LINE : saved.indicator;
    s_boot_muted = saved.boot_muted > 0;
    s_voice_mode = saved.voice_mode > 0;
    s_rotation = saved.rotation < 0 ? 0 : saved.rotation;
    s_brightness = saved.brightness < 0 ? SETTINGS_BRIGHTNESS_MEDIUM : saved.brightness;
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

uint8_t settings_store_brightness(void)
{
    return s_brightness;
}

void settings_store_set_brightness(uint8_t preset)
{
    s_brightness = settings_brightness_preset(preset);
    save_u8("brightness", s_brightness);
}
