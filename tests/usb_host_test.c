#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio_capture_input.h"
#include "freertos/task.h"
#include "mic_mute.h"
#include "mute_platform.h"
#include "settings_store.h"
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
static bool locked;
static bool boot_muted;
static unsigned preference_reads;
static unsigned cue_count;
static cue_t last_cue;
static unsigned attempts;
static bool send_ok;

void mute_lock_acquire(void)
{
    assert(!locked);
    locked = true;
}

void mute_lock_release(void)
{
    assert(locked);
    locked = false;
}

bool settings_store_boot_muted(void)
{
    ++preference_reads;
    return boot_muted;
}

void mute_queue_cue(cue_t cue)
{
    assert(locked);
    ++cue_count;
    last_cue = cue;
}

bool mute_send_notification(void)
{
    assert(locked);
    ++attempts;
    return send_ok;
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
    assert(preference_reads == 1 && audio_capture_is_muted());
    assert(audio_capture_read_mono(mono, 1, 1001) == 0 && mono[0] == 0);
    assert(!audio_capture_meter(1001).streaming);
    mic_mute_set(false);
    assert(!audio_capture_is_muted());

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
    assert(preference_reads == 2 && audio_capture_is_muted());
    audio_capture_read_mono(mono, 1, 700001);
    assert(!audio_capture_meter(700001).streaming);
    mic_mute_set(false);
    assert(!audio_capture_is_muted());

    now_us = 800000;
    voxorb_usb_mic_interface_changed(true);
    audio_capture_read_mono(mono, 1, 800001);
    assert(audio_capture_meter(800001).streaming);
    now_us = 900000;
    tud_umount_cb();
    assert(usb_host_epoch() == ++epoch);
    assert(!audio_capture_meter(900000).streaming);
}

static void test_waiting_for_host_mute(void)
{
    boot_muted = false;
    tud_mount_cb();
    assert(mic_mute_is_waiting() && audio_capture_is_muted());
    assert(last_cue == CUE_STOP);
    unsigned cues = cue_count;
    mic_mute_set(false);
    assert(!mic_mute_is_waiting() && !audio_capture_is_muted());
    assert(cue_count == cues);
    mic_mute_set(true);
    assert(audio_capture_is_muted() && last_cue == CUE_DOWNSTEP && cue_count == cues + 1);
    mic_mute_set(true);
    assert(cue_count == cues + 1);
    mic_mute_set(false);
    assert(!audio_capture_is_muted() && last_cue == CUE_UPSTEP && cue_count == cues + 2);
    mic_mute_notify_host();
    assert(attempts == 0);

    tud_mount_cb();
    cues = cue_count;
    mic_mute_set(true);
    assert(!mic_mute_is_waiting() && audio_capture_is_muted() && cue_count == cues);
    mic_mute_set(false);
    assert(last_cue == CUE_UPSTEP && cue_count == cues + 1);
}

static void test_boot_muted_reconnect(void)
{
    // A tap can also end the wait when the host never writes.
    boot_muted = false;
    tud_mount_cb();
    boot_muted = true;
    mic_mute_toggle();
    assert(!mic_mute_is_waiting() && !audio_capture_is_muted());
    assert(last_cue == CUE_UPSTEP);
    tud_suspend_cb(false);
    tud_resume_cb();
    assert(!audio_capture_is_muted());

    // Remount drops the old notification and samples the new preference once.
    const unsigned reads = preference_reads;
    tud_mount_cb();
    assert(preference_reads == reads + 1 && last_cue == CUE_STOP);
    assert(!mic_mute_is_waiting() && audio_capture_is_muted());
    mic_mute_notify_host();
    assert(attempts == 0);
    boot_muted = false;
    const unsigned cues = cue_count;
    mic_mute_set(false);
    mic_mute_set(true);
    mic_mute_set(false);
    assert(audio_capture_is_muted() && cue_count == cues);
    mic_mute_notify_host();
    assert(attempts == 1);

    ready_answer = false;
    tud_suspend_cb(false);
    mic_mute_toggle();
    mic_mute_notify_host();
    assert(audio_capture_is_muted() && attempts == 1);
    tud_resume_cb();
    ready_answer = true;
    send_ok = true;
    mic_mute_notify_host();
    mic_mute_notify_host();
    assert(attempts == 2);
    mic_mute_set(false);
    assert(audio_capture_is_muted() && cue_count == cues);
    mic_mute_notify_host();
    assert(attempts == 3);

    const audio_capture_frame_t held = {{500, 500}};
    const audio_capture_frame_t fresh = {{50, 50}};
    int16_t mono = 1;
    voxorb_usb_mic_interface_changed(true);
    submit_current(&held, 1);
    assert(audio_capture_read_mono(&mono, 1, now_us + 1) == 0 && mono == 0);

    mic_mute_toggle();
    assert(!audio_capture_is_muted() && last_cue == CUE_UPSTEP);
    submit_current(&fresh, 1);
    assert(audio_capture_read_mono(&mono, 1, now_us + 2) == 1 && mono == 200);
    mic_mute_notify_host();
    assert(attempts == 4);
    mic_mute_set(true);
    mic_mute_set(false);
    assert(!audio_capture_is_muted());
    assert(preference_reads == reads + 1);
    tud_umount_cb();
    tud_mount_cb();
    assert(mic_mute_is_waiting() && audio_capture_is_muted());
    assert(!locked);
}

int main(void)
{
    usb_host_start();
    assert(tasks_created == 1);
    assert(strcmp(task_name, "usb_host") == 0);
    assert(task_stack == 3072 && task_priority == 3);

    test_microphone_stream_transitions();
    test_waiting_for_host_mute();
    test_boot_muted_reconnect();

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

    puts("USB host stream and mute transitions passed");
    return 0;
}
