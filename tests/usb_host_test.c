#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio_capture_input.h"
#include "freertos/task.h"
#include "mic_mute.h"
#include "usb_host.h"

static void submit_current(const audio_capture_frame_t *frames, size_t count)
{
    audio_capture_submit(frames, count, audio_capture_input_generation());
}

static bool ready_answer = true;
static bool mounted_answer = true;
static bool connected_answer = true;
static bool suspended_answer;
static int64_t now_us;
static unsigned mute_resets;

void mic_mute_wait_for_host(void)
{
    ++mute_resets;
    audio_capture_reset_muted();
}

void mic_mute_notify_host(void)
{
}

// Records the one task usb_host_start creates. The task body never runs on the host.
static const char *task_name;
static uint32_t task_stack;
static uint32_t task_priority;
static unsigned tasks_created;

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                       uint32_t priority, TaskHandle_t *handle)
{
    (void)fn;
    (void)arg;
    (void)handle;
    task_name = name;
    task_stack = stack;
    task_priority = priority;
    ++tasks_created;
    return pdPASS;
}

void vTaskDelay(uint32_t ticks)
{
    (void)ticks;
}

int64_t esp_timer_get_time(void)
{
    return now_us;
}

bool tud_ready(void)
{
    return ready_answer;
}

bool tud_mounted(void)
{
    return mounted_answer;
}

bool tud_connected(void)
{
    return connected_answer;
}

bool tud_suspended(void)
{
    return suspended_answer;
}

void tud_mount_cb(void);
void tud_umount_cb(void);
void tud_suspend_cb(bool remote_wakeup_en);
void tud_resume_cb(void);
void voxorb_usb_mic_interface_changed(bool active);

static void test_microphone_stream_transitions(void)
{
    const audio_capture_frame_t old = {{1000, 1000}};
    const audio_capture_frame_t fresh = {{50, 50}};
    int16_t mono[AUDIO_CAPTURE_SAMPLE_RATE / 10];
    unsigned epoch = usb_host_epoch();

    now_us = 1000;
    tud_mount_cb();
    assert(usb_host_epoch() == ++epoch);
    assert(mute_resets == 1 && audio_capture_is_muted());
    assert(audio_capture_read_mono(mono, 1, 1001) == 0 && mono[0] == 0);
    assert(!audio_capture_meter(1001).streaming);
    assert(audio_capture_set_muted(false));

    submit_current(&old, 1);
    now_us = 2000;
    voxorb_usb_mic_interface_changed(true);
    submit_current(&fresh, 1);
    assert(audio_capture_read_mono(mono, 0, 2001) == 0);
    assert(!audio_capture_meter(2001).streaming);
    assert(audio_capture_read_mono(mono, 1, 2000) == 0 && mono[0] == 0);
    assert(!audio_capture_meter(2001).streaming);
    assert(audio_capture_read_mono(mono, 2, 2001) == 1);
    assert(mono[0] == 200 && mono[1] == 0);
    assert(audio_capture_meter(2001).streaming);

    now_us = 3000;
    tud_suspend_cb(false);
    assert(usb_host_epoch() == ++epoch);
    assert(!audio_capture_meter(3000).streaming);
    submit_current(&old, 1);
    now_us = 4000;
    tud_resume_cb();
    assert(usb_host_epoch() == epoch);
    submit_current(&fresh, 1);

    // A delayed pull from before resume must leave the fresh frame for the live stream.
    assert(audio_capture_read_mono(mono, 1, 3999) == 0 && mono[0] == 0);
    assert(!audio_capture_meter(4000).streaming);
    assert(audio_capture_read_mono(mono, sizeof(mono) / sizeof(mono[0]), 4001) == 1);
    assert(mono[0] == 200 && mono[1] == 0);
    const audio_capture_meter_t meter = audio_capture_meter(4001);
    assert(meter.streaming && meter.completed_windows == 1 && meter.peak == 200);

    now_us = 5000;
    voxorb_usb_mic_interface_changed(false);
    audio_capture_read_mono(mono, 1, 300000);
    assert(!audio_capture_meter(504001).streaming);

    now_us = 600000;
    voxorb_usb_mic_interface_changed(true);
    audio_capture_read_mono(mono, 1, 600001);
    assert(audio_capture_meter(600001).streaming);
    now_us = 700000;
    // TinyUSB can mount again after a silent bus reset with no unmount callback.
    tud_mount_cb();
    assert(usb_host_epoch() == ++epoch);
    assert(mute_resets == 2 && audio_capture_is_muted());
    audio_capture_read_mono(mono, 1, 700001);
    assert(!audio_capture_meter(700001).streaming);
    assert(audio_capture_set_muted(false));

    now_us = 800000;
    voxorb_usb_mic_interface_changed(true);
    audio_capture_read_mono(mono, 1, 800001);
    assert(audio_capture_meter(800001).streaming);
    now_us = 900000;
    tud_umount_cb();
    assert(usb_host_epoch() == ++epoch);
    assert(!audio_capture_meter(900000).streaming);
}

int main(void)
{
    usb_host_start();
    assert(tasks_created == 1);
    assert(strcmp(task_name, "usb_host") == 0);
    assert(task_stack == 3072 && task_priority == 3);

    test_microphone_stream_transitions();

    // A silent bus reset: still mounted to OTA, but not ready for the UI or mute.
    ready_answer = false;
    assert(!usb_host_ready());
    assert(usb_host_mounted());
    ready_answer = true;
    assert(usb_host_ready());

    // The debug report reads all four flags in one snapshot.
    suspended_answer = true;
    usb_host_state_t state = usb_host_state();
    assert(state.connected && state.mounted && state.suspended && state.ready);
    suspended_answer = false;

    puts("USB host microphone stream transitions passed");
    return 0;
}
