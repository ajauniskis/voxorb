#include "usb_host.h"

#include <stdatomic.h>

#include "audio_capture.h"
#include "esp_timer.h"
#include "mic_mute.h"
#include "tusb.h"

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
    audio_capture_set_usb_interface_active(false, esp_timer_get_time());
    mic_mute_wait_for_host();
    audio_capture_set_usb_host_active(true, esp_timer_get_time());
    bus_changed();
}

void tud_umount_cb(void)
{
    audio_capture_set_usb_host_active(false, esp_timer_get_time());
    audio_capture_set_usb_interface_active(false, esp_timer_get_time());
    bus_changed();
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    audio_capture_set_usb_host_active(false, esp_timer_get_time());
}

void tud_resume_cb(void)
{
    audio_capture_set_usb_host_active(true, esp_timer_get_time());
}

// Called by the UAC component when the microphone alternate setting changes.
void voxorb_usb_mic_interface_changed(bool active)
{
    audio_capture_set_usb_interface_active(active, esp_timer_get_time());
}
