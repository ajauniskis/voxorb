#include "afe_replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "afe_replay";

static int16_t average3(int16_t a, int16_t b, int16_t c)
{
    return (int16_t)(((int32_t)a + b + c) / 3);
}

static bool parse_config(const char *config, const char **format, int *slot, bool *agc)
{
    *agc = false;
    if (strcmp(config, "s0-ns") == 0 || strcmp(config, "s0-ns-agc") == 0) {
        *format = "M";
        *slot = 0;
        *agc = strcmp(config, "s0-ns-agc") == 0;
        return true;
    }
    if (strcmp(config, "s1-ns") == 0 || strcmp(config, "s1-ns-agc") == 0) {
        *format = "M";
        *slot = 1;
        *agc = strcmp(config, "s1-ns-agc") == 0;
        return true;
    }
    if (strcmp(config, "mm-se") == 0 || strcmp(config, "mm-se-agc") == 0) {
        *format = "MM";
        *slot = -1;
        *agc = strcmp(config, "mm-se-agc") == 0;
        return true;
    }
    return false;
}

size_t afe_replay_process(const char *config, const int16_t *stereo_48k, size_t frames,
                          int16_t *out_samples, size_t out_capacity, char *error, size_t error_size)
{
    const char *format = NULL;
    int slot = 0;
    bool agc = false;
    if (!parse_config(config, &format, &slot, &agc)) {
        snprintf(error, error_size, "unknown config");
        return 0;
    }

    const size_t frames_16k = frames / 3;
    const int channels = format[1] == 'M' ? 2 : 1;
    int16_t *feed_src = heap_caps_malloc(frames_16k * channels * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!feed_src) {
        snprintf(error, error_size, "no memory for 16 kHz input");
        return 0;
    }
    for (size_t i = 0; i < frames_16k; ++i) {
        const int16_t *a = stereo_48k + (i * 3) * 2;
        const int16_t slot0 = average3(a[0], a[2], a[4]);
        const int16_t slot1 = average3(a[1], a[3], a[5]);
        if (channels == 1) {
            feed_src[i] = slot == 0 ? slot0 : slot1;
        } else {
            feed_src[i * 2] = slot0;
            feed_src[i * 2 + 1] = slot1;
        }
    }

    afe_config_t *afe_config = afe_config_init(format, NULL, AFE_TYPE_VC, AFE_MODE_HIGH_PERF);
    if (!afe_config) {
        heap_caps_free(feed_src);
        snprintf(error, error_size, "afe_config_init failed");
        return 0;
    }
    afe_config->aec_init = false;
    // ESP-SR 2.6.2 prioritizes SE over NS on two-mic input, and uses only the first mic if SE is off.
    afe_config->se_init = channels == 2;
    afe_config->vad_init = false;
    afe_config->wakenet_init = false;
    afe_config->ns_init = channels == 1;
    afe_config->afe_ns_mode = AFE_NS_MODE_WEBRTC;
    afe_config->agc_init = agc;
    afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;

    const esp_afe_sr_iface_t *afe = esp_afe_handle_from_config(afe_config);
    esp_afe_sr_data_t *afe_data = afe ? afe->create_from_config(afe_config) : NULL;
    afe_config_free(afe_config);
    if (!afe_data) {
        heap_caps_free(feed_src);
        snprintf(error, error_size, "AFE create failed");
        return 0;
    }

    const int chunk = afe->get_feed_chunksize(afe_data);
    const int feed_channels = afe->get_feed_channel_num(afe_data);
    int16_t *chunk_buf = heap_caps_malloc(chunk * feed_channels * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!chunk_buf) {
        afe->destroy(afe_data);
        heap_caps_free(feed_src);
        snprintf(error, error_size, "no memory for AFE chunk");
        return 0;
    }

    size_t produced = 0;
    size_t fed = 0;
    bool failed = false;
    while (fed < frames_16k) {
        const size_t remain = frames_16k - fed;
        const size_t take = remain < (size_t)chunk ? remain : (size_t)chunk;
        memset(chunk_buf, 0, chunk * feed_channels * sizeof(int16_t));
        memcpy(chunk_buf, feed_src + fed * feed_channels, take * feed_channels * sizeof(int16_t));
        afe->feed(afe_data, chunk_buf);
        fed += take;
        afe_fetch_result_t *result = afe->fetch_with_delay(afe_data, pdMS_TO_TICKS(1000));
        if (!result || result->ret_value == ESP_FAIL) {
            failed = true;
            break;
        }
        const size_t samples = result->data_size / sizeof(int16_t);
        if (produced + samples > out_capacity) {
            failed = true;
            break;
        }
        memcpy(out_samples + produced, result->data, samples * sizeof(int16_t));
        produced += samples;
    }
    for (int drain = 0; !failed && drain < 8; ++drain) {
        afe_fetch_result_t *result = afe->fetch_with_delay(afe_data, pdMS_TO_TICKS(20));
        if (!result || result->ret_value == ESP_FAIL || result->data_size == 0) {
            break;
        }
        const size_t samples = result->data_size / sizeof(int16_t);
        if (produced + samples > out_capacity) {
            failed = true;
            break;
        }
        memcpy(out_samples + produced, result->data, samples * sizeof(int16_t));
        produced += samples;
    }

    heap_caps_free(chunk_buf);
    afe->destroy(afe_data);
    heap_caps_free(feed_src);
    if (failed || produced < frames_16k / 2) {
        snprintf(error, error_size, failed ? "AFE fetch failed" : "AFE output truncated");
        ESP_LOGE(TAG, "replay %s failed", config);
        return 0;
    }
    return produced;
}
