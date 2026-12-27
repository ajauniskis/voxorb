#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tusb.h"
#include "usb_host.h"
#include "usb_update.h"
#include "../audio_capture.h"
#include "../battery.h"
#include "../mic_mute.h"
#include "../ui.h"
#include "../voice.h"
#include "sdkconfig.h"
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
#include "../afe_replay.h"
#include "esp_heap_caps.h"
#endif

#define FRAME_START "\0VOXORB1 "
#define SCREEN_END "\0VOXORB1 END\n"

static vprintf_like_t s_uart_vprintf;
static SemaphoreHandle_t s_tx_lock;
static bool s_microphone_ready;

// UART keeps every line. CDC drops lines during a reply or when its FIFO is full.
static int usb_log_vprintf(const char *fmt, va_list args)
{
    va_list usb_args;
    va_copy(usb_args, args);
    const int n = s_uart_vprintf(fmt, args);

    if (tud_cdc_connected() && xSemaphoreTake(s_tx_lock, 0) == pdTRUE) {
        char line[160];
        const int usb_n = vsnprintf(line, sizeof(line), fmt, usb_args);
        if (usb_n > 0) {
            const size_t len = (size_t)usb_n < sizeof(line) ? (size_t)usb_n : sizeof(line) - 1;
            tud_cdc_write(line, len);
            tud_cdc_write_flush();
        }
        xSemaphoreGive(s_tx_lock);
    }
    va_end(usb_args);
    return n;
}

static bool send_bytes(const void *data, size_t length)
{
    const uint8_t *next = data;
    TickType_t last_write = xTaskGetTickCount();

    while (length && tud_cdc_connected()) {
        const size_t available = tud_cdc_write_available();
        const size_t count = available ? tud_cdc_write(next, TU_MIN(length, available)) : 0;
        if (count) {
            next += count;
            length -= count;
            last_write = xTaskGetTickCount();
        } else {
            if (xTaskGetTickCount() - last_write >= pdMS_TO_TICKS(1000)) {
                break;
            }
            vTaskDelay(1);
        }
        tud_cdc_write_flush();
    }
    return length == 0;
}

static bool send_dev_header(const char *token, const char *response);

static bool send_screen(const char *token)
{
    lv_draw_buf_t image;
    if (!ui_debug_snapshot(&image)) {
        return send_dev_header(token, "ERROR display unavailable");
    }

    char header[64];
    const size_t row_bytes = image.header.w * 2;
    const int n = snprintf(header, sizeof(header), "SCREEN %u %u %u",
                           (unsigned)image.header.w, (unsigned)image.header.h,
                           (unsigned)(row_bytes * image.header.h));
    bool ok = n > 0 && (size_t)n < sizeof(header) && send_dev_header(token, header);
    for (unsigned y = 0; ok && y < image.header.h; ++y) {
        ok = send_bytes(image.data + y * image.header.stride, row_bytes);
    }
    free(image.data);
    return ok && send_bytes(SCREEN_END, sizeof(SCREEN_END) - 1);
}

static bool add_optional_bool(cJSON *object, const char *name, int value)
{
    return value < 0 ? cJSON_AddNullToObject(object, name) != NULL
                     : cJSON_AddBoolToObject(object, name, value != 0) != NULL;
}

static bool add_optional_number(cJSON *object, const char *name, int value)
{
    return value < 0 ? cJSON_AddNullToObject(object, name) != NULL
                     : cJSON_AddNumberToObject(object, name, value) != NULL;
}

static bool add_display_state(cJSON *root)
{
    cJSON *ui = cJSON_AddObjectToObject(root, "ui");
    cJSON *settings = cJSON_AddObjectToObject(root, "settings");
    cJSON *current = cJSON_AddObjectToObject(settings, "current");
    cJSON *saved = cJSON_AddObjectToObject(settings, "saved");
    ui_debug_state_t state = {
        .boot_muted = -1, .rotation = -1, .voice_mode = -1,
        .saved_boot_muted = -1, .saved_rotation = -1, .saved_voice_mode = -1,
        .indicator = -1, .saved_indicator = -1,
        .brightness = -1, .saved_brightness = -1,
    };
    const bool readable = ui_debug_get_state(&state);
    const int rotation = state.rotation < 0 ? -1 : state.rotation * 90;
    const int saved_rotation = state.saved_rotation < 0 ? -1 : (state.saved_rotation & 3) * 90;
    const char *indicator_names[] = {"line", "bars", "wave"};
    const char *brightness_names[] = {"low", "medium", "high"};
    const char *options = "{\"boot_muted\":[false,true],\"rotation_degrees\":[0,90,180,270],"
                          "\"indicator\":[\"line\",\"bars\",\"wave\"],"
                          "\"brightness\":[\"low\",\"medium\",\"high\"]"
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
                          ",\"mode\":[\"raw\",\"voice\"]"
#endif
                          "}";
    return cJSON_AddRawToObject(ui, "screens", "[\"boot\",\"boot_error\",\"microphone\",\"settings\",\"no_host\",\"blank\"]") &&
           (state.active_screen ? cJSON_AddStringToObject(ui, "active_screen", state.active_screen)
                                : cJSON_AddNullToObject(ui, "active_screen")) &&
           cJSON_AddBoolToObject(ui, "readable", readable) &&
           (state.mic_mode ? cJSON_AddStringToObject(ui, "mic_mode", state.mic_mode)
                           : cJSON_AddNullToObject(ui, "mic_mode")) &&
           add_optional_bool(ui, "streaming_cue", state.mic_mode ? state.streaming_cue : -1) &&
           add_optional_bool(ui, "dimmed", state.mic_mode ? state.dimmed : -1) &&
           add_optional_number(ui, "meter_width_px", state.mic_mode ? state.meter_width : -1) &&
           add_optional_bool(ui, "waiting_for_host_mute", state.mic_mode ? state.waiting_for_host_mute : -1) &&
           (state.mic_mode ? cJSON_AddStringToObject(ui, "battery_label", state.battery_label)
                           : cJSON_AddNullToObject(ui, "battery_label")) &&
           add_optional_bool(ui, "battery_absent_icon", state.mic_mode ? state.battery_absent : -1) &&
           add_optional_bool(ui, "battery_charging_icon", state.mic_mode ? state.battery_charging : -1) &&
           cJSON_AddRawToObject(settings, "options", options) &&
           add_optional_bool(current, "boot_muted", state.boot_muted) &&
           add_optional_number(current, "rotation_degrees", rotation) &&
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
           cJSON_AddNullToObject(current, "mode") &&
#else
           (state.voice_mode < 0 ? cJSON_AddNullToObject(current, "mode")
                                 : cJSON_AddStringToObject(current, "mode",
                                                           state.voice_mode ? "voice" : "raw")) &&
#endif
           (state.indicator < 0 ? cJSON_AddNullToObject(current, "indicator")
                                : cJSON_AddStringToObject(current, "indicator", indicator_names[state.indicator])) &&
           (state.saved_indicator < 0 ? cJSON_AddNullToObject(saved, "indicator")
                                      : cJSON_AddStringToObject(saved, "indicator", indicator_names[state.saved_indicator])) &&
           (state.brightness < 0 || state.brightness > 2
                ? cJSON_AddNullToObject(current, "brightness")
                : cJSON_AddStringToObject(current, "brightness", brightness_names[state.brightness])) &&
           add_optional_bool(saved, "boot_muted", state.saved_boot_muted) &&
           add_optional_number(saved, "rotation_degrees", saved_rotation) &&
           (state.saved_voice_mode < 0 ? cJSON_AddNullToObject(saved, "mode")
                                       : cJSON_AddStringToObject(saved, "mode",
                                                                 state.saved_voice_mode ? "voice" : "raw")) &&
           (state.saved_brightness < 0 || state.saved_brightness > 2
                ? cJSON_AddNullToObject(saved, "brightness")
                : cJSON_AddStringToObject(saved, "brightness", brightness_names[state.saved_brightness]));
}

static unsigned cpu_busy_percent(void)
{
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
    const uint32_t idle = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(0) +
                          (uint32_t)ulTaskGetIdleRunTimeCounterForCore(1);
    const uint32_t total = (uint32_t)portGET_RUN_TIME_COUNTER_VALUE() * 2;
    if (!total) {
        return 0;
    }
    const uint32_t idle_percent = idle * 100 / total;
    return idle_percent > 100 ? 0 : 100 - idle_percent;
#else
    return 0;
#endif
}

static bool add_runtime_state(cJSON *root)
{
    const int64_t now = esp_timer_get_time();
    const usb_host_state_t host = usb_host_state();
    const audio_capture_meter_t meter = audio_capture_meter(now);
    const audio_capture_stats_t stats = audio_capture_stats();
    const battery_status_t battery = battery_status();
    const esp_app_desc_t *app = esp_app_get_description();
    char version[sizeof(app->version) + 1] = {0};
    memcpy(version, app->version, sizeof(app->version));

    cJSON *firmware = cJSON_AddObjectToObject(root, "firmware");
    cJSON *usb = cJSON_AddObjectToObject(root, "usb");
    cJSON *power = cJSON_AddObjectToObject(root, "battery");
    cJSON *audio = cJSON_AddObjectToObject(root, "audio");
    return cJSON_AddStringToObject(firmware, "version", version) &&
           cJSON_AddNumberToObject(firmware, "boot_id", usb_update_boot_id()) &&
           cJSON_AddNumberToObject(firmware, "uptime_ms", now / 1000) &&
           cJSON_AddBoolToObject(usb, "connected", host.connected) &&
           cJSON_AddBoolToObject(usb, "mounted", host.mounted) &&
           cJSON_AddBoolToObject(usb, "suspended", host.suspended) &&
           cJSON_AddBoolToObject(usb, "ready", host.ready) &&
           add_optional_bool(usb, "vbus_good", battery.vbus_good) &&
           add_optional_bool(power, "present", battery.present) &&
           add_optional_bool(power, "charging", battery.charging) &&
           add_optional_number(power, "percent", battery.percent) &&
           cJSON_AddBoolToObject(audio, "microphone_ready", s_microphone_ready) &&
           cJSON_AddBoolToObject(audio, "muted", meter.muted) &&
           cJSON_AddBoolToObject(audio, "streaming", host.ready && meter.streaming) &&
           cJSON_AddBoolToObject(audio, "waiting_for_host_mute", mic_mute_is_waiting()) &&
           cJSON_AddNumberToObject(audio, "peak_pcm", meter.peak) &&
           cJSON_AddNumberToObject(audio, "peak_generation", meter.peak_generation) &&
           cJSON_AddNumberToObject(audio, "completed_windows", meter.completed_windows) &&
           cJSON_AddNumberToObject(audio, "underrun_frames", stats.underrun_frames) &&
           cJSON_AddNumberToObject(audio, "overrun_frames", stats.overrun_frames) &&
           cJSON_AddNumberToObject(audio, "read_failures", stats.read_failures) &&
           cJSON_AddNumberToObject(audio, "latency_us", voice_latency_us()) &&
           cJSON_AddNumberToObject(audio, "heap_free", esp_get_free_heap_size()) &&
           cJSON_AddNumberToObject(audio, "heap_min_free", esp_get_minimum_free_heap_size()) &&
           cJSON_AddNumberToObject(audio, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) &&
           cJSON_AddNumberToObject(audio, "cpu_percent", cpu_busy_percent());
}

static bool send_dev_header(const char *token, const char *response)
{
    char header[64] = FRAME_START;
    const size_t prefix = sizeof(FRAME_START) - 1;
    const int n = token[0] ? snprintf(header + prefix, sizeof(header) - prefix, "%s %s\n", token, response)
                           : snprintf(header + prefix, sizeof(header) - prefix, "%s\n", response);
    return n > 0 && (size_t)n < sizeof(header) - prefix && send_bytes(header, prefix + n);
}

static bool send_state(const char *token)
{
    cJSON *root = cJSON_CreateObject();
    char *json = NULL;
    if (cJSON_AddNumberToObject(root, "schema_version", 1) &&
        add_display_state(root) && add_runtime_state(root)) {
        json = cJSON_PrintUnformatted(root);
    }
    cJSON_Delete(root);
    if (!json) {
        return send_dev_header(token, "ERROR state unavailable");
    }

    char response[24];
    const size_t length = strlen(json);
    const int n = snprintf(response, sizeof(response), "STATE %zu", length);
    const bool ok = n > 0 && (size_t)n < sizeof(response) &&
                    send_dev_header(token, response) && send_bytes(json, length);
    cJSON_free(json);
    return ok;
}

static bool valid_token(const char *token)
{
    return strlen(token) == 8 && strspn(token, "0123456789abcdef") == 8;
}

static bool run_command(const char *command)
{
    // UI requests carry a token so a previous response cannot acknowledge a new action.
    char token[9] = {0};
    if (strncmp(command, "ui ", 3) == 0 && strlen(command) > 12 && command[11] == ' ') {
        memcpy(token, command + 3, 8);
        token[8] = '\0';
        if (valid_token(token)) {
            command += 12;
        } else {
            return send_dev_header("", "ERROR unknown command");
        }
    }

    if (strcmp(command, "screen") == 0) {
        return send_screen(token);
    }

    if (strncmp(command, "state ", 6) == 0 && valid_token(command + 6)) {
        return send_state(command + 6);
    }

    if (strncmp(command, "restart ", 8) == 0 && valid_token(command + 8)) {
        if (!usb_update_reserve_restart()) {
            return send_dev_header(command + 8, "ERROR firmware update in progress");
        }
        send_dev_header(command + 8, "OK");
        vTaskDelay(pdMS_TO_TICKS(100));
        usb_restart_after_disconnect();
    }

    if (strcmp(command, "battery") == 0) {
        const battery_status_t status = battery_status();
        if (status.percent == BATTERY_UNKNOWN) {
            return send_dev_header(token, "BATTERY unavailable");
        }
        if (status.percent == BATTERY_ABSENT) {
            return send_dev_header(token, "BATTERY absent");
        }

        char reply[40];
        const int n = snprintf(reply, sizeof(reply), "BATTERY %d %s",
                               status.percent, status.charging > 0 ? "charging" : "idle");
        return n > 0 && (size_t)n < sizeof(reply) && send_dev_header(token, reply);
    }

    if (strcmp(command, "power") == 0) {
        if (ui_debug_power_press()) {
            return send_dev_header(token, "OK");
        }
        return send_dev_header(token, "ERROR display unavailable");
    }

    char x[4], y[4], space[2], extra;
    if (strncmp(command, "tap ", 4) == 0 &&
        sscanf(command + 4, "%3[0-9]%1[ ]%3[0-9]%c", x, space, y, &extra) == 3) {
        if (ui_debug_tap(atoi(x), atoi(y))) {
            return send_dev_header(token, "OK");
        }
        return send_dev_header(token, "ERROR invalid coordinates or display unavailable");
    }

#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    if (strncmp(command, "replay ", 7) == 0) {
        char token[9] = {0};
        char config[16] = {0};
        unsigned frames = 0;
        if (sscanf(command + 7, "%8s %15s %u", token, config, &frames) != 3 || !valid_token(token) ||
            frames == 0 || frames > 48000 * 30) {
            return send_dev_header("", "ERROR invalid replay");
        }
        const size_t stereo_bytes = frames * 2 * sizeof(int16_t);
        int16_t *stereo = heap_caps_malloc(stereo_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        int16_t *processed = heap_caps_malloc((frames / 3 + 8192) * sizeof(int16_t),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!stereo || !processed) {
            heap_caps_free(stereo);
            heap_caps_free(processed);
            return send_dev_header(token, "ERROR replay memory");
        }
        if (!send_dev_header(token, "READY")) {
            heap_caps_free(stereo);
            heap_caps_free(processed);
            return false;
        }
        uint8_t *next = (uint8_t *)stereo;
        size_t remaining = stereo_bytes;
        TickType_t last_read = xTaskGetTickCount();
        while (remaining && tud_cdc_connected()) {
            const uint32_t count = tud_cdc_read(next, remaining);
            if (count) {
                next += count;
                remaining -= count;
                last_read = xTaskGetTickCount();
            } else if (xTaskGetTickCount() - last_read >= pdMS_TO_TICKS(5000)) {
                break;
            } else {
                taskYIELD();
            }
        }
        if (remaining) {
            heap_caps_free(stereo);
            heap_caps_free(processed);
            char truncated[40];
            snprintf(truncated, sizeof(truncated), "ERROR replay truncated %u", (unsigned)remaining);
            return send_dev_header(token, truncated);
        }
        char failure[48] = {0};
        const size_t produced = afe_replay_process(config, stereo, frames, processed,
                                                   frames / 3 + 8192, failure, sizeof(failure));
        heap_caps_free(stereo);
        if (!produced) {
            heap_caps_free(processed);
            char reply[64];
            snprintf(reply, sizeof(reply), "ERROR %s", failure[0] ? failure : "replay failed");
            return send_dev_header(token, reply);
        }
        char pcm_header[24];
        snprintf(pcm_header, sizeof(pcm_header), "PCM %u\n", (unsigned)(produced * sizeof(int16_t)));
        const bool ok = send_bytes(pcm_header, strlen(pcm_header)) &&
                        send_bytes(processed, produced * sizeof(int16_t));
        heap_caps_free(processed);
        return ok;
    }
#endif

    static const char error[] = FRAME_START "ERROR unknown command\n";
    return send_bytes(error, sizeof(error) - 1);
}

static void usb_debug_task(void *arg)
{
    (void)arg;
    char command[80];
    size_t length = sizeof(command);

    for (;;) {
        if (!tud_cdc_connected()) {
            length = sizeof(command);
        } else {
            uint8_t input[32];
            const uint32_t count = tud_cdc_read(input, sizeof(input));
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t c = input[i];
                if (c == '\0') {
                    // Start a new request even if the previous client disconnected mid-command.
                    length = 0;
                } else if (length < sizeof(command)) {
                    if (c == '\n') {
                        command[length] = '\0';
                        xSemaphoreTake(s_tx_lock, portMAX_DELAY);
                        if (!run_command(command)) {
                            tud_cdc_write_clear();
                        }
                        xSemaphoreGive(s_tx_lock);
                        length = sizeof(command);
                    } else if (c >= ' ' && c <= '~' && length < sizeof(command) - 1) {
                        command[length++] = c;
                    } else {
                        length = sizeof(command);
                    }
                }
            }
        }
        vTaskDelay(1);
    }
}

void usb_debug_start(bool microphone_ready)
{
    s_microphone_ready = microphone_ready;
    // Snapshot renders LVGL widgets on this task, with the same stack budget as the BSP renderer.
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    const uint32_t stack = 16 * 1024;
#else
    const uint32_t stack = 8 * 1024;
#endif
    if (s_tx_lock && xTaskCreate(usb_debug_task, "usb_debug", stack, NULL, 2, NULL) != pdPASS) {
        ESP_LOGE("usb_debug", "Failed to start CDC command task");
    }
}

void usb_log_start(void)
{
    s_tx_lock = xSemaphoreCreateMutex();
    if (s_tx_lock) {
        s_uart_vprintf = esp_log_set_vprintf(usb_log_vprintf);
    }
}
