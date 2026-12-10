#include "mic_mute.h"

#include "audio_capture.h"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "voxorb_mute";

enum {
    SPEAKER_VOLUME = 75,
    SPEAKER_BLOCK_FRAMES = AUDIO_CAPTURE_SAMPLE_RATE / 200,
};

typedef enum {
    CUE_STOP,
    CUE_DOWNSTEP,
    CUE_UPSTEP,
} cue_t;

// Issue #42's selected prototype cues, rendered as normalized 48 kHz mono S16LE.
extern const uint8_t downstep_pcm[] asm("_binary_downstep_pcm_start");
extern const uint8_t downstep_pcm_end[] asm("_binary_downstep_pcm_end");
extern const uint8_t upstep_pcm[] asm("_binary_upstep_pcm_start");
extern const uint8_t upstep_pcm_end[] asm("_binary_upstep_pcm_end");

// Keep the shared state and the latest cue in the same order across both controls.
static SemaphoreHandle_t mute_lock;
static QueueHandle_t cue_requests;

void mic_mute_init(void)
{
    static StaticSemaphore_t lock_storage;
    static StaticQueue_t queue_storage;
    static uint8_t request_storage[sizeof(cue_t)];
    mute_lock = xSemaphoreCreateMutexStatic(&lock_storage);
    cue_requests = xQueueCreateStatic(1, sizeof(cue_t), request_storage, &queue_storage);
}

static void set_muted_locked(bool muted)
{
    if (audio_capture_set_muted(muted)) {
        const cue_t cue = muted ? CUE_DOWNSTEP : CUE_UPSTEP;
        xQueueOverwrite(cue_requests, &cue);
    }
}

void mic_mute_set(bool muted)
{
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    set_muted_locked(muted);
    xSemaphoreGive(mute_lock);
}

void mic_mute_toggle(void)
{
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    set_muted_locked(!audio_capture_is_muted());
    xSemaphoreGive(mute_lock);
}

void mic_mute_reset(void)
{
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    audio_capture_reset_mute();
    const cue_t cue = CUE_STOP;
    xQueueOverwrite(cue_requests, &cue);
    xSemaphoreGive(mute_lock);
}

static esp_codec_dev_handle_t open_speaker(void)
{
    if (i2c_master_probe(bsp_i2c_get_handle(), ES8311_CODEC_DEFAULT_ADDR >> 1, 50) != ESP_OK) {
        ESP_LOGW(TAG, "ES8311 unavailable");
        return NULL;
    }

    esp_codec_dev_handle_t speaker = bsp_audio_codec_speaker_init();
    // Match the microphone's duplex format so the speaker never changes the capture clock or slots.
    esp_codec_dev_sample_info_t format = {
        .sample_rate = AUDIO_CAPTURE_SAMPLE_RATE,
        .bits_per_sample = 16,
        .channel = 2,
    };
    if (!speaker ||
        esp_codec_dev_set_out_vol(speaker, SPEAKER_VOLUME) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_open(speaker, &format) != ESP_CODEC_DEV_OK) {
        esp_codec_dev_delete(speaker);
        ESP_LOGW(TAG, "Speaker initialization failed");
        return NULL;
    }
    return speaker;
}

static void speaker_task(void *arg)
{
    (void)arg;
    esp_codec_dev_handle_t speaker = open_speaker();
    if (!speaker) {
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "Mute cues ready at volume %d", SPEAKER_VOLUME);

    const uint8_t *pcm = NULL;
    size_t remaining = 0;
    int16_t stereo[SPEAKER_BLOCK_FRAMES][2];

    for (;;) {
        cue_t request;
        if (xQueueReceive(cue_requests, &request, remaining ? 0 : portMAX_DELAY) == pdTRUE) {
            if (request == CUE_STOP) {
                remaining = 0;
                continue;
            }
            pcm = request == CUE_DOWNSTEP ? downstep_pcm : upstep_pcm;
            const uint8_t *end = request == CUE_DOWNSTEP ? downstep_pcm_end : upstep_pcm_end;
            remaining = (end - pcm) / sizeof(int16_t);
        }

        // Recheck the latest cue between 5 ms writes; keep TX running for the shared I2S clock.
        const size_t frames = remaining < SPEAKER_BLOCK_FRAMES ? remaining : SPEAKER_BLOCK_FRAMES;
        for (size_t i = 0; i < frames; ++i) {
            const int16_t sample = (uint16_t)pcm[0] | ((uint16_t)pcm[1] << 8);
            stereo[i][0] = sample;
            stereo[i][1] = sample;
            pcm += sizeof(sample);
        }
        const int result = esp_codec_dev_write(speaker, stereo, frames * sizeof(stereo[0]));
        if (result != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "Speaker write failed (%d)", result);
            remaining = 0;
            continue;
        }
        remaining -= frames;
    }
}

void mic_mute_start_speaker(void)
{
    if (xTaskCreate(speaker_task, "mute_cue", 4096, NULL, 4, NULL) != pdPASS) {
        ESP_LOGW(TAG, "Speaker task failed to start");
    }
}
