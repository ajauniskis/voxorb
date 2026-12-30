#include <string.h>

#include "sdkconfig.h"
#include "audio_capture_input.h"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mic_mute.h"
#include "settings_store.h"
#include "ui.h"
#include "usb_device_uac.h"
#include "usb/usb_host.h"
#include "usb/usb_update.h"

#if CONFIG_VOXORB_USB_CDC_LOG
void usb_log_start(void);
void usb_debug_start(bool microphone_ready);
#endif

static const char *TAG = "voxorb";

static void usb_mic_set_mute(uint32_t mute, void *ctx)
{
    (void)ctx;
    mic_mute_set(mute != 0);
}

static uint32_t usb_mic_get_mute(void *ctx)
{
    (void)ctx;
    return audio_capture_is_muted();
}

static esp_err_t usb_mic_input(uint8_t *buf, size_t len, size_t *bytes_read, void *ctx)
{
    (void)ctx;
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    audio_capture_read_stereo((int16_t *)buf, len / (2 * sizeof(int16_t)), esp_timer_get_time());
#else
    audio_capture_read_mono((int16_t *)buf, len / sizeof(int16_t), esp_timer_get_time());
#endif
    *bytes_read = len;
    return ESP_OK;
}

static int read_microphone(void *context, audio_capture_frame_t *frames, size_t count)
{
    _Static_assert(ESP_CODEC_DEV_OK == 0, "Capture reader success must be zero");
    return esp_codec_dev_read(context, frames, count * sizeof(*frames));
}

static void capture_task(void *arg)
{
    audio_capture_frame_t frames[AUDIO_CAPTURE_SAMPLE_RATE / 100];

    for (;;) {
        const int result = audio_capture_read_input(read_microphone, arg, frames,
                                                    sizeof(frames) / sizeof(frames[0]));
        if (result != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "Microphone read failed (%d)", result);
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

static bool microphone_start(void)
{
    // Probe before asking the BSP to initialize the codec, which assumes board hardware.
    if (bsp_i2c_init() != ESP_OK ||
        i2c_master_probe(bsp_i2c_get_handle(), ES7210_CODEC_DEFAULT_ADDR >> 1, 50) != ESP_OK) {
        ESP_LOGW(TAG, "ES7210 unavailable");
        return false;
    }

    // The ES7210 uses two Philips I2S slots when its two onboard inputs are enabled.
    const i2s_std_config_t i2s = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_CAPTURE_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                     I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = BSP_I2S_MCLK,
            .bclk = BSP_I2S_SCLK,
            .ws = BSP_I2S_LCLK,
            .dout = BSP_I2S_DOUT,
            .din = BSP_I2S_DSIN,
        },
    };
    if (bsp_audio_init(&i2s) != ESP_OK) {
        ESP_LOGE(TAG, "I2S initialization failed");
        return false;
    }

    esp_codec_dev_handle_t microphone = bsp_audio_codec_microphone_init();
    esp_codec_dev_sample_info_t format = {
        .sample_rate = AUDIO_CAPTURE_SAMPLE_RATE,
        .bits_per_sample = 16,
        .channel = 2,
    };
    if (!microphone ||
        esp_codec_dev_set_in_gain(microphone, 33.0f) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_open(microphone, &format) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Microphone initialization failed");
        return false;
    }

    // Opening the optional speaker briefly stops TX, which drives the shared I2S clock.
    mic_mute_start_speaker(&format);
    if (xTaskCreate(capture_task, "capture", 4096, microphone, 5, NULL) != pdPASS) {
        esp_codec_dev_close(microphone);
        ESP_LOGE(TAG, "Microphone capture task failed to start");
        return false;
    }
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    ESP_LOGI(TAG, "ES7210 capture started at 48000 Hz, 16-bit stereo; USB output is raw stereo");
#else
    ESP_LOGI(TAG, "ES7210 capture started at 48000 Hz, 16-bit stereo; USB output is mono");
#endif

    return true;
}

static void display_task(void *arg)
{
    (void)arg;
    ui_start();
    vTaskDelete(NULL);
}

void app_main(void)
{
#if CONFIG_VOXORB_USB_CDC_LOG
    usb_log_start(); // Before the first log line. Lines sent before the host opens the port are dropped.
#endif
    ESP_LOGI(TAG, "Firmware baseline ready");
    usb_update_start();

    settings_store_init();
    // Initialize the shared bus once before touch and audio can request it concurrently.
    if (bsp_i2c_init() != ESP_OK ||
        xTaskCreate(display_task, "display_start", 6144, NULL, 1, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Display task failed to start");
    }
    mic_mute_init();
    usb_host_start();

    // Start USB first so the microphone enumerates even when the codec is absent.
    uac_device_config_t uac = {
        .input_cb = usb_mic_input,
        .set_mute_cb = usb_mic_set_mute,
        .get_mute_cb = usb_mic_get_mute,
    };
    uac.mic_itf_num = 1; // Interface 1 is the microphone streaming interface in the composite descriptors.
    if (uac_device_init(&uac) != ESP_OK) {
        ESP_LOGE(TAG, "USB microphone initialization failed");
        ui_boot_finish(BOOT_USB_ERROR);
        return;
    }

    bool microphone_ready = microphone_start();
    if (microphone_ready) {
        usb_update_startup_complete();
    }
    settings_store_apply_audio_mode();
#if CONFIG_VOXORB_USB_CDC_LOG
    usb_debug_start(microphone_ready);
#endif

    ui_boot_finish(microphone_ready ? BOOT_READY : BOOT_MIC_ERROR);
    int64_t last_report_us = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        const int64_t now_us = esp_timer_get_time();
        audio_capture_maintain(now_us);
        if (!microphone_ready || now_us - last_report_us < 10000000) {
            continue;
        }
        last_report_us = now_us;
        const audio_capture_stats_t stats = audio_capture_stats();
        ESP_LOGI(TAG, "Capture buffer frames: underrun=%u overrun=%u",
                 stats.underrun_frames, stats.overrun_frames);
#if CONFIG_VOXORB_USB_CDC_LOG
        ESP_LOGI(TAG, "Runtime: latency_us=%u heap_free=%u heap_min_free=%u",
                 stats.latency_us, (unsigned)esp_get_free_heap_size(),
                 (unsigned)esp_get_minimum_free_heap_size());
#endif
    }
}
