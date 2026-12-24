#include "voice.h"

#include <string.h>

#ifdef ESP_PLATFORM
#include "audio_capture_input.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#endif

static bool running;

static int16_t saturate(int32_t sample)
{
    return sample > INT16_MAX ? INT16_MAX : sample < INT16_MIN ? INT16_MIN : (int16_t)sample;
}

#ifndef ESP_PLATFORM
static bool fail_start;
static int16_t pending[2];
static unsigned pending_count;
static int16_t ready[3];
static unsigned ready_count;
static unsigned ready_pos;
static int16_t last_16k;
static bool have_last_16k;

static int16_t ns_process(int16_t sample)
{
    // Host stub: identity. This is not an ESP-SR listening test.
    return sample;
}

static void emit_16k(int16_t sample)
{
    sample = ns_process(sample);
    if (!have_last_16k) {
        ready[0] = ready[1] = ready[2] = sample;
    } else {
        const int32_t delta = (int32_t)sample - last_16k;
        ready[0] = last_16k;
        ready[1] = saturate(last_16k + delta / 3);
        ready[2] = saturate(last_16k + (2 * delta) / 3);
    }
    last_16k = sample;
    have_last_16k = true;
    ready_count = 3;
    ready_pos = 0;
}

static void push_slot0(int16_t sample)
{
    pending[pending_count++] = sample;
    if (pending_count < 3) {
        return;
    }
    const int16_t averaged = (int16_t)(((int32_t)pending[0] + pending[1] + pending[2]) / 3);
    pending_count = 0;
    emit_16k(averaged);
}

void voice_test_fail_start(bool fail)
{
    fail_start = fail;
}

void voice_render_mono(const audio_capture_frame_t *frames, size_t frames_copied, size_t count,
                       int16_t *samples)
{
    size_t produced = 0;
    size_t consumed = 0;
    while (produced < count) {
        if (ready_pos < ready_count) {
            samples[produced++] = saturate((int32_t)ready[ready_pos++] * 4);
            continue;
        }
        if (consumed >= frames_copied) {
            samples[produced++] = 0;
            continue;
        }
        push_slot0(frames[consumed++].pcm[0]);
    }
}

void voice_reset(void)
{
    pending_count = 0;
    ready_count = 0;
    ready_pos = 0;
    have_last_16k = false;
    last_16k = 0;
}

bool voice_start(void)
{
    if (fail_start) {
        running = false;
        return false;
    }
    voice_reset();
    running = true;
    return true;
}

void voice_stop(void)
{
    running = false;
    voice_reset();
}

void voice_poll(void)
{
}
#else
static const char *TAG = "voxorb_voice";
static const esp_afe_sr_iface_t *afe;
static esp_afe_sr_data_t *afe_data;
static int16_t *chunk_buf;
static int feed_chunk;
static SemaphoreHandle_t feed_done;
static SemaphoreHandle_t fetch_done;
static int16_t output[AUDIO_CAPTURE_CAPACITY];
static unsigned output_read;
static unsigned output_write;
static int16_t slot0_pending[2];
static unsigned slot0_pending_count;
static int16_t feed_pending[1024];
static unsigned feed_pending_count;
static int16_t last_16k;
static bool have_last_16k;
static portMUX_TYPE output_lock = portMUX_INITIALIZER_UNLOCKED;

static void output_push(int16_t sample)
{
    portENTER_CRITICAL(&output_lock);
    if (output_write - output_read < AUDIO_CAPTURE_CAPACITY) {
        output[output_write % AUDIO_CAPTURE_CAPACITY] = sample;
        ++output_write;
    }
    portEXIT_CRITICAL(&output_lock);
}

static void emit_upsampled(int16_t sample)
{
    int16_t frames[3];
    if (!have_last_16k) {
        frames[0] = frames[1] = frames[2] = sample;
    } else {
        const int32_t delta = (int32_t)sample - last_16k;
        frames[0] = last_16k;
        frames[1] = saturate(last_16k + delta / 3);
        frames[2] = saturate(last_16k + (2 * delta) / 3);
    }
    last_16k = sample;
    have_last_16k = true;
    for (unsigned i = 0; i < 3; ++i) {
        output_push(saturate((int32_t)frames[i] * 4));
    }
}

static void feed_ready_chunk(void)
{
    if (!afe || !afe_data || feed_pending_count < (unsigned)feed_chunk) {
        return;
    }
    memcpy(chunk_buf, feed_pending, feed_chunk * sizeof(int16_t));
    feed_pending_count -= feed_chunk;
    memmove(feed_pending, feed_pending + feed_chunk, feed_pending_count * sizeof(int16_t));
    afe->feed(afe_data, chunk_buf);
}

static void voice_feed_task(void *arg)
{
    (void)arg;
    audio_capture_frame_t frames[48];
    while (running) {
        const size_t copied = audio_capture_read(frames, 48);
        if (!copied) {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }
        for (size_t i = 0; i < copied; ++i) {
            slot0_pending[slot0_pending_count++] = frames[i].pcm[0];
            if (slot0_pending_count < 3) {
                continue;
            }
            if (feed_pending_count < sizeof(feed_pending) / sizeof(feed_pending[0])) {
                feed_pending[feed_pending_count++] =
                    (int16_t)(((int32_t)slot0_pending[0] + slot0_pending[1] + slot0_pending[2]) / 3);
            }
            slot0_pending_count = 0;
            feed_ready_chunk();
        }
    }
    xSemaphoreGive(feed_done);
    vTaskDelete(NULL);
}

static void voice_fetch_task(void *arg)
{
    (void)arg;
    while (running) {
        afe_fetch_result_t *result = afe->fetch_with_delay(afe_data, pdMS_TO_TICKS(50));
        if (!result || result->data_size <= 0) {
            continue;
        }
        if (result->ret_value == ESP_FAIL) {
            ESP_LOGE(TAG, "Voice fetch failed");
            running = false;
            break;
        }
        const size_t samples = (size_t)result->data_size / sizeof(int16_t);
        const int16_t *data = result->data;
        for (size_t i = 0; i < samples; ++i) {
            emit_upsampled(data[i]);
        }
    }
    xSemaphoreGive(fetch_done);
    vTaskDelete(NULL);
}

static void destroy_afe(void)
{
    if (afe && afe_data) {
        afe->destroy(afe_data);
    }
    afe_data = NULL;
    afe = NULL;
    if (chunk_buf) {
        heap_caps_free(chunk_buf);
        chunk_buf = NULL;
    }
}

void voice_reset(void)
{
    portENTER_CRITICAL(&output_lock);
    output_read = output_write = 0;
    portEXIT_CRITICAL(&output_lock);
    slot0_pending_count = 0;
    feed_pending_count = 0;
    have_last_16k = false;
    last_16k = 0;
}

bool voice_start(void)
{
    if (running && afe_data) {
        return true;
    }
    voice_stop();

    afe_config_t *afe_config = afe_config_init("M", NULL, AFE_TYPE_VC, AFE_MODE_HIGH_PERF);
    if (!afe_config) {
        ESP_LOGE(TAG, "afe_config_init failed");
        return false;
    }
    afe_config->aec_init = false;
    afe_config->se_init = false;
    afe_config->vad_init = false;
    afe_config->wakenet_init = false;
    afe_config->ns_init = true;
    afe_config->afe_ns_mode = AFE_NS_MODE_WEBRTC;
    afe_config->agc_init = false;
    afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;

    afe = esp_afe_handle_from_config(afe_config);
    afe_data = afe ? afe->create_from_config(afe_config) : NULL;
    afe_config_free(afe_config);
    if (!afe_data) {
        ESP_LOGE(TAG, "AFE create failed");
        afe = NULL;
        return false;
    }

    feed_chunk = afe->get_feed_chunksize(afe_data);
    const int feed_channels = afe->get_feed_channel_num(afe_data);
    if (feed_chunk <= 0 || feed_chunk > (int)(sizeof(feed_pending) / sizeof(feed_pending[0])) ||
        feed_channels != 1) {
        ESP_LOGE(TAG, "Unexpected AFE feed shape");
        destroy_afe();
        return false;
    }
    chunk_buf = heap_caps_malloc(feed_chunk * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    feed_done = xSemaphoreCreateBinary();
    fetch_done = xSemaphoreCreateBinary();
    if (!chunk_buf || !feed_done || !fetch_done) {
        ESP_LOGE(TAG, "Voice start ran out of memory");
        voice_stop();
        return false;
    }

    voice_reset();
    running = true;
    if (xTaskCreate(voice_feed_task, "voice_feed", 4096, NULL, 5, NULL) != pdPASS ||
        xTaskCreate(voice_fetch_task, "voice_fetch", 8192, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Voice tasks failed");
        voice_stop();
        return false;
    }
    return true;
}

void voice_stop(void)
{
    const bool had_tasks = feed_done || fetch_done;
    running = false;
    if (had_tasks) {
        if (feed_done) {
            xSemaphoreTake(feed_done, pdMS_TO_TICKS(200));
            vSemaphoreDelete(feed_done);
            feed_done = NULL;
        }
        if (fetch_done) {
            xSemaphoreTake(fetch_done, pdMS_TO_TICKS(200));
            vSemaphoreDelete(fetch_done);
            fetch_done = NULL;
        }
    }
    destroy_afe();
    voice_reset();
}

size_t voice_read_mono(int16_t *samples, size_t count)
{
    size_t copied = 0;
    portENTER_CRITICAL(&output_lock);
    while (copied < count && output_read != output_write) {
        samples[copied++] = output[output_read % AUDIO_CAPTURE_CAPACITY];
        ++output_read;
    }
    portEXIT_CRITICAL(&output_lock);
    while (copied < count) {
        samples[copied++] = 0;
    }
    return copied;
}

void voice_poll(void)
{
    if (!running && afe_data) {
        voice_stop();
    }
}
#endif

bool voice_is_running(void)
{
    return running;
}
