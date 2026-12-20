#include "usb_host.h"

#include <stdatomic.h>

#include "audio_capture.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mic_mute.h"
#include "tusb.h"

static const char *TAG = "usb_host";

// The only writer of the USB session. Audio and mute get pushed state from these callbacks.
static atomic_uint bus_epoch;

usb_host_state_t usb_host_state(void)
{
    return (usb_host_state_t){
        .connected = tud_connected(),
        .mounted = tud_mounted(),
        .suspended = tud_suspended(),
        .ready = tud_ready(),
    };
}

bool usb_host_ready(void)
{
    return tud_ready();
}

bool usb_host_mounted(void)
{
    return tud_mounted();
}

unsigned usb_host_epoch(void)
{
    return atomic_load_explicit(&bus_epoch, memory_order_relaxed);
}

static void bus_changed(void)
{
    atomic_fetch_add_explicit(&bus_epoch, 1, memory_order_relaxed);
}

void tud_mount_cb(void)
{
    mic_mute_wait_for_host();
    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, esp_timer_get_time());
    bus_changed();
}

void tud_umount_cb(void)
{
    audio_capture_usb_transition(MICROPHONE_STREAM_UNMOUNTED, esp_timer_get_time());
    bus_changed();
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    audio_capture_usb_transition(MICROPHONE_STREAM_SUSPENDED, esp_timer_get_time());
    bus_changed();
}

void tud_resume_cb(void)
{
    audio_capture_usb_transition(MICROPHONE_STREAM_RESUMED, esp_timer_get_time());
}

// Mute cues reach the host from here, not the UI timer, so a busy screen can't delay them.
static void notify_task(void *arg)
{
    (void)arg;
    for (;;) {
        mic_mute_notify_host();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void usb_host_start(void)
{
    if (xTaskCreate(notify_task, "usb_host", 3072, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Mute notify task failed to start");
    }
}

// Called by the UAC component when the microphone alternate setting changes.
void voxorb_usb_mic_interface_changed(bool active)
{
    const microphone_stream_event_t event = active ? MICROPHONE_STREAM_INTERFACE_SELECTED
                                                   : MICROPHONE_STREAM_INTERFACE_DESELECTED;
    audio_capture_usb_transition(event, esp_timer_get_time());
}
