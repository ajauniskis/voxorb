#include "mic_mute.h"

#include <stdatomic.h>

#include "audio_capture.h"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "settings_store.h"
#include "tusb.h"
#include "uac_descriptors.h"
#include "usb/usb_host.h"

static const char *TAG = "voxorb_mute";

enum {
    SPEAKER_VOLUME = 75,
    SPEAKER_BLOCK_FRAMES = AUDIO_CAPTURE_SAMPLE_RATE / 200,
    CUE_SETTLE_US = 35000,
    ES8311_DAC_MUTE_REGISTER = 0x31,
    ES8311_DAC_MUTE_MASK = 0x60,
};

typedef enum {
    CUE_STOP,
    CUE_DOWNSTEP,
    CUE_UPSTEP,
} cue_t;

typedef struct {
    cue_t cue;
    int64_t play_at;
} cue_request_t;

// The PCM payloads of issue #42's selected 48 kHz mono S16LE WAVs.
extern const uint8_t downstep_pcm[] asm("_binary_downstep_pcm_start");
extern const uint8_t downstep_pcm_end[] asm("_binary_downstep_pcm_end");
extern const uint8_t upstep_pcm[] asm("_binary_upstep_pcm_start");
extern const uint8_t upstep_pcm_end[] asm("_binary_upstep_pcm_end");

// Keep the shared state and the latest cue in the same order across both controls.
static SemaphoreHandle_t mute_lock;
static QueueHandle_t cue_requests;
static atomic_bool waiting_for_host;
// Strict boot muted: host unmutes are ignored until a tap.
static atomic_bool boot_held;
static bool notification_pending;

void mic_mute_init(void)
{
    static StaticSemaphore_t lock_storage;
    static StaticQueue_t queue_storage;
    static uint8_t request_storage[sizeof(cue_request_t)];
    mute_lock = xSemaphoreCreateMutexStatic(&lock_storage);
    cue_requests = xQueueCreateStatic(1, sizeof(cue_request_t), request_storage, &queue_storage);
    mic_mute_wait_for_host();
}

static void set_muted_locked(bool muted, bool play_cue)
{
    if (audio_capture_set_muted(muted) && play_cue) {
        const cue_request_t request = {
            .cue = muted ? CUE_DOWNSTEP : CUE_UPSTEP,
            .play_at = esp_timer_get_time() + CUE_SETTLE_US,
        };
        xQueueOverwrite(cue_requests, &request);
    }
}

void mic_mute_set(bool muted)
{
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    if (!muted && atomic_load(&boot_held)) {
        // Ignore the host unmute and re-announce the mute so the host re-reads the real state.
        notification_pending = true;
    } else {
        set_muted_locked(muted, !mic_mute_is_waiting());
        atomic_store(&waiting_for_host, false);
    }
    xSemaphoreGive(mute_lock);
}

void mic_mute_toggle(void)
{
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    if (usb_host_ready()) {
        set_muted_locked(!audio_capture_is_muted(), true);
        atomic_store(&waiting_for_host, false);
        atomic_store(&boot_held, false);
        notification_pending = true;
    }
    xSemaphoreGive(mute_lock);
}

void mic_mute_wait_for_host(void)
{
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    audio_capture_reset_muted();
    // Boot muted skips the host sync: the mic stays muted until a tap. Host unmutes are ignored meanwhile.
    atomic_store(&waiting_for_host, !settings_store_boot_muted());
    atomic_store(&boot_held, settings_store_boot_muted());
    notification_pending = false;
    const cue_request_t request = { .cue = CUE_STOP };
    xQueueOverwrite(cue_requests, &request);
    xSemaphoreGive(mute_lock);
}

bool mic_mute_is_waiting(void)
{
    return atomic_load(&waiting_for_host);
}

void mic_mute_notify_host(void)
{
#if CFG_TUD_AUDIO_ENABLE_INTERRUPT_EP
    // Master-channel CUR tells the host to reread the Feature Unit's mute controls.
    const audio_interrupt_data_t notification = {
        .bAttribute = AUDIO_CS_REQ_CUR,
        .wValue_cs = AUDIO_FU_CTRL_MUTE,
        .wIndex_entity_id = UAC2_ENTITY_MIC_FEATURE_TERMINAL,
    };
    xSemaphoreTake(mute_lock, portMAX_DELAY);
    if (notification_pending && usb_host_ready() && tud_audio_int_write(&notification)) {
        notification_pending = false;
    }
    xSemaphoreGive(mute_lock);
#endif
}

static esp_codec_dev_handle_t open_speaker(esp_codec_dev_sample_info_t *format)
{
    if (i2c_master_probe(bsp_i2c_get_handle(), ES8311_CODEC_DEFAULT_ADDR >> 1, 50) != ESP_OK) {
        ESP_LOGW(TAG, "ES8311 unavailable");
        return NULL;
    }

    esp_codec_dev_handle_t speaker = bsp_audio_codec_speaker_init();
    if (!speaker ||
        esp_codec_dev_set_out_vol(speaker, SPEAKER_VOLUME) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_open(speaker, format) != ESP_CODEC_DEV_OK) {
        esp_codec_dev_delete(speaker);
        ESP_LOGW(TAG, "Speaker initialization failed");
        return NULL;
    }
    return speaker;
}

static bool set_speaker_muted(esp_codec_dev_handle_t speaker, bool muted)
{
    // The pinned esp_codec_dev_set_out_mute discards the codec's I2C error.
    int reg;
    if (esp_codec_dev_read_reg(speaker, ES8311_DAC_MUTE_REGISTER, &reg) == ESP_CODEC_DEV_OK) {
        reg &= ~ES8311_DAC_MUTE_MASK;
        if (muted) {
            reg |= ES8311_DAC_MUTE_MASK;
        }
        if (esp_codec_dev_write_reg(speaker, ES8311_DAC_MUTE_REGISTER, reg) == ESP_CODEC_DEV_OK) {
            return true;
        }
    }
    ESP_LOGW(TAG, "Speaker mute update failed");
    return false;
}

static void speaker_task(void *arg)
{
    esp_codec_dev_handle_t speaker = arg;
    ESP_LOGI(TAG, "Mute cues ready at volume %d", SPEAKER_VOLUME);

    // The BSP uses default DMA sizing and clears sent buffers. Allow one extra block for the FIFO and DAC.
    const i2s_chan_config_t dma = I2S_CHANNEL_DEFAULT_CONFIG(CONFIG_BSP_I2S_NUM, I2S_ROLE_MASTER);
    const int64_t drain_us = (dma.dma_desc_num + 1) * dma.dma_frame_num * 1000000LL /
                             AUDIO_CAPTURE_SAMPLE_RATE;
    int64_t drains_at = 0;
    bool speaker_muted = false;
    const uint8_t *pcm = NULL;
    size_t remaining = 0;
    audio_capture_frame_t stereo[SPEAKER_BLOCK_FRAMES];

    for (;;) {
        cue_request_t request;
        if (xQueueReceive(cue_requests, &request, remaining ? 0 : portMAX_DELAY) == pdTRUE) {
            remaining = 0;
            if (esp_timer_get_time() < drains_at) {
                if (!set_speaker_muted(speaker, true)) {
                    break;
                }
                speaker_muted = true;
            }
            // Let old DMA samples drain silently while rapid reversals can replace the request.
            for (;;) {
                const int64_t ready_at = request.play_at > drains_at ? request.play_at : drains_at;
                const int64_t delay = ready_at - esp_timer_get_time();
                if (delay <= 0) {
                    break;
                }
                xQueueReceive(cue_requests, &request, pdMS_TO_TICKS(delay / 1000) + 1);
            }
            if (request.cue == CUE_STOP) {
                continue;
            }
            if (speaker_muted && !set_speaker_muted(speaker, false)) {
                break;
            }
            speaker_muted = false;
            cue_request_t newer;
            if (xQueuePeek(cue_requests, &newer, 0) == pdTRUE) {
                continue;
            }
            pcm = request.cue == CUE_DOWNSTEP ? downstep_pcm : upstep_pcm;
            const uint8_t *end = request.cue == CUE_DOWNSTEP ? downstep_pcm_end : upstep_pcm_end;
            remaining = (end - pcm) / sizeof(int16_t);
        }

        // Recheck the latest cue between 5 ms writes; keep TX running for the shared I2S clock.
        const size_t frames = remaining < SPEAKER_BLOCK_FRAMES ? remaining : SPEAKER_BLOCK_FRAMES;
        for (size_t i = 0; i < frames; ++i) {
            const int16_t sample = (uint16_t)pcm[0] | ((uint16_t)pcm[1] << 8);
            stereo[i].pcm[0] = sample;
            stereo[i].pcm[1] = sample;
            pcm += sizeof(sample);
        }
        const int result = esp_codec_dev_write(speaker, stereo, frames * sizeof(stereo[0]));
        drains_at = esp_timer_get_time() + drain_us;
        if (result != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "Speaker write failed (%d)", result);
            remaining = 0;
            continue;
        }
        remaining -= frames;
    }
    esp_codec_dev_delete(speaker);
    vTaskDelete(NULL);
}

void mic_mute_start_speaker(esp_codec_dev_sample_info_t *format)
{
    esp_codec_dev_handle_t speaker = open_speaker(format);
    if (!speaker) {
        return;
    }
    if (xTaskCreate(speaker_task, "mute_cue", 4096, speaker, 4, NULL) != pdPASS) {
        esp_codec_dev_delete(speaker);
        ESP_LOGW(TAG, "Speaker task failed to start");
    }
}
