#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "freertos/task.h"
#include "usb_host.h"

// Each stub appends one letter, so the test checks the exact order usb_host drives the modules.
// I/i: microphone interface on/off. H/h: host active on/off. W: wait for host mute.
static char calls[16];
static unsigned call_count;
static bool ready_answer = true;
static bool mounted_answer = true;
static bool connected_answer = true;
static bool suspended_answer = false;

static void record(char c)
{
    calls[call_count++] = c;
    calls[call_count] = '\0';
}

void audio_capture_set_usb_host_active(bool active, int64_t now_us)
{
    (void)now_us;
    record(active ? 'H' : 'h');
}

void audio_capture_set_usb_interface_active(bool active, int64_t now_us)
{
    (void)now_us;
    record(active ? 'I' : 'i');
}

void mic_mute_wait_for_host(void)
{
    record('W');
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
    return 0;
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

static void reset(void)
{
    call_count = 0;
    calls[0] = '\0';
}

static void expect_calls(const char *expected)
{
    assert(strcmp(calls, expected) == 0);
    reset();
}

int main(void)
{
    usb_host_start();
    assert(tasks_created == 1);
    assert(strcmp(task_name, "usb_host") == 0);
    assert(task_stack == 3072 && task_priority == 3);

    unsigned epoch = usb_host_epoch();

    tud_mount_cb();
    expect_calls("iWH");
    assert(usb_host_epoch() == epoch + 1);
    epoch = usb_host_epoch();

    tud_suspend_cb(false);
    expect_calls("h");
    assert(usb_host_epoch() == epoch + 1);
    epoch = usb_host_epoch();

    tud_resume_cb();
    expect_calls("H");

    tud_umount_cb();
    expect_calls("hi");
    assert(usb_host_epoch() == epoch + 1);

    voxorb_usb_mic_interface_changed(true);
    expect_calls("I");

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

    return 0;
}
