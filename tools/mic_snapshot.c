/* One-off board diagnostic. See docs/development.md for build instructions. */
#include <stdlib.h>

#include "audio_capture.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char ready[] = "VOXORB_READY\n";
static const char pcm[] = "VOXORB_PCM\n";
static const char failed[] = "VOXORB_FAILED\n";

static bool send_bytes(const void *data, size_t size)
{
    const uint8_t *bytes = data;
    while (size != 0) {
        size_t chunk = size < 1024 ? size : 1024;
        int written = usb_serial_jtag_write_bytes(bytes, chunk, pdMS_TO_TICKS(1000));
        if (written <= 0) {
            return false;
        }
        bytes += written;
        size -= written;
    }
    return true;
}

void mic_snapshot(void)
{
    const size_t total = 5 * AUDIO_CAPTURE_SAMPLE_RATE;
    audio_capture_frame_t *snapshot = heap_caps_malloc(total * sizeof(*snapshot), MALLOC_CAP_SPIRAM);
    const usb_serial_jtag_driver_config_t usb = {
        .tx_buffer_size = 4096,
        .rx_buffer_size = 128, // The driver requires more than one 64-byte packet.
    };
    if (!snapshot) {
        ESP_LOGE("mic_snapshot", "Could not allocate the PCM snapshot in PSRAM");
        return;
    }
    esp_err_t err = usb_serial_jtag_driver_install(&usb);
    if (err != ESP_OK) {
        ESP_LOGE("mic_snapshot", "USB serial initialization failed: %s", esp_err_to_name(err));
        free(snapshot);
        return;
    }

    for (;;) {
        char command;
        if (usb_serial_jtag_read_bytes(&command, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (command == '?') {
            send_bytes(ready, sizeof(ready) - 1);
            continue;
        }
        if (command != 'R') {
            continue;
        }

        const unsigned read_failures = audio_capture_stats().read_failures;
        // Discard any audio retained before the explicit recording command.
        audio_capture_read(snapshot, AUDIO_CAPTURE_CAPACITY);
        const unsigned overrun = audio_capture_stats().overrun_frames;
        const TickType_t start = xTaskGetTickCount();
        size_t recorded = 0;
        while (recorded < total && xTaskGetTickCount() - start < pdMS_TO_TICKS(10000)) {
            const size_t remaining = total - recorded;
            const size_t chunk = remaining < 960 ? remaining : 960;
            recorded += audio_capture_read(snapshot + recorded, chunk);
            vTaskDelay(1);
        }

        const audio_capture_stats_t stats = audio_capture_stats();
        if (recorded != total || stats.overrun_frames != overrun ||
            stats.read_failures != read_failures) {
            send_bytes(failed, sizeof(failed) - 1);
            continue;
        }
        if (send_bytes(pcm, sizeof(pcm) - 1)) {
            send_bytes(snapshot, total * sizeof(*snapshot));
        }
    }
}
