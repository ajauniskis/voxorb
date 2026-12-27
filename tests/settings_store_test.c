#include <assert.h>
#include <string.h>

#include "audio_capture.h"
#include "nvs_flash.h"
#include "settings_store.h"

typedef struct {
    const char *key;
    esp_err_t status;
    uint8_t value;
} entry_t;

static entry_t entries[] = {
    {"boot_muted", ESP_ERR_NVS_NOT_FOUND, 0},
    {"rotation", ESP_ERR_NVS_NOT_FOUND, 0},
    {"mode", ESP_ERR_NVS_NOT_FOUND, 0},
    {"brightness", ESP_ERR_NVS_NOT_FOUND, 0},
    {"indicator", ESP_ERR_NVS_NOT_FOUND, 0},
};
static esp_err_t open_result;
static bool fail_write;
static bool fail_voice;
static audio_capture_mode_t running;
static unsigned mode_requests;

static entry_t *lookup(const char *key)
{
    for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i) {
        if (strcmp(entries[i].key, key) == 0) {
            return &entries[i];
        }
    }
    assert(false);
    return NULL;
}

esp_err_t nvs_flash_init(void) { return ESP_OK; }
esp_err_t nvs_flash_erase(void) { assert(false); return ESP_FAIL; }
void nvs_close(nvs_handle_t handle) { (void)handle; }
esp_err_t nvs_commit(nvs_handle_t handle) { assert(handle == NVS_READWRITE); return ESP_OK; }

esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle)
{
    assert(strcmp(name, "voxorb") == 0);
    *handle = mode;
    return open_result;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value)
{
    assert(handle == NVS_READONLY);
    entry_t *entry = lookup(key);
    *value = entry->value;
    return entry->status;
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    assert(handle == NVS_READWRITE);
    if (fail_write) {
        return ESP_FAIL;
    }
    entry_t *entry = lookup(key);
    entry->status = ESP_OK;
    entry->value = value;
    return ESP_OK;
}

void settings_store_apply_display(void) {}
audio_capture_mode_t audio_capture_mode(void) { return running; }

bool audio_capture_set_mode(audio_capture_mode_t mode)
{
    ++mode_requests;
    running = fail_voice ? AUDIO_CAPTURE_MODE_RAW : mode;
    return running == mode;
}

static void check_defaults(void)
{
    settings_store_init();
    const settings_snapshot_t snapshot = settings_store_snapshot();
    assert(snapshot.saved.boot_muted == 0 && snapshot.saved.rotation == 0);
    assert(snapshot.saved.voice_mode == 0 && snapshot.saved.indicator == INDICATOR_LINE);
    assert(snapshot.saved.brightness == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(snapshot.current.brightness == SETTINGS_BRIGHTNESS_MEDIUM);
}

int main(void)
{
    open_result = ESP_ERR_NVS_NOT_FOUND;
    check_defaults();
    open_result = ESP_OK;
    check_defaults();

    settings_store_set_boot_muted(true);
    settings_store_set_rotation(2);
    settings_store_set_indicator(INDICATOR_WAVE);
    settings_store_set_brightness(SETTINGS_BRIGHTNESS_LOW);
    fail_write = true;
    settings_store_set_brightness(SETTINGS_BRIGHTNESS_HIGH);
    settings_snapshot_t snapshot = settings_store_snapshot();
    assert(snapshot.current.brightness == SETTINGS_BRIGHTNESS_HIGH);
    assert(snapshot.saved.brightness == SETTINGS_BRIGHTNESS_LOW);
    assert(snapshot.saved.boot_muted == 1 && snapshot.saved.rotation == 2);
    assert(snapshot.saved.indicator == INDICATOR_WAVE);
    fail_write = false;

    lookup("brightness")->status = ESP_FAIL;
    settings_store_init();
    snapshot = settings_store_snapshot();
    assert(snapshot.current.brightness == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(snapshot.saved.brightness == -1 && snapshot.saved.rotation == 2);

    nvs_set_u8(NVS_READWRITE, "brightness", 255);
    nvs_set_u8(NVS_READWRITE, "indicator", 255);
    nvs_set_u8(NVS_READWRITE, "rotation", 7);
    nvs_set_u8(NVS_READWRITE, "mode", 1);
    settings_store_init();
    fail_voice = true;
    settings_store_apply_audio_mode();
    snapshot = settings_store_snapshot();
    assert(snapshot.saved.rotation == 3 && snapshot.current.rotation == 3);
    assert(snapshot.saved.brightness == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(snapshot.current.brightness == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(snapshot.saved.indicator == INDICATOR_LINE && snapshot.current.indicator == INDICATOR_LINE);
    assert(snapshot.saved.voice_mode == 1);
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    assert(snapshot.current.voice_mode == -1 && mode_requests == 0);
#else
    assert(snapshot.current.voice_mode == 0 && mode_requests == 1);
    fail_voice = false;
    settings_store_init();
    settings_store_apply_audio_mode();
    assert(settings_store_snapshot().current.voice_mode == 1);
#endif

    open_result = ESP_FAIL;
    snapshot = settings_store_snapshot();
    assert(snapshot.saved.boot_muted == -1 && snapshot.saved.rotation == -1);
    assert(snapshot.saved.brightness == -1 && snapshot.saved.indicator == -1);
    assert(snapshot.saved.voice_mode == -1 && snapshot.current.rotation == 3);
    return 0;
}
