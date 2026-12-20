#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "usb/usb_update_receive.h"

static int slot;
static char calls[64];
static size_t call_count;
static usb_update_result_t select_result, begin_result, write_result, end_result, activate_result;
static bool extent_ok, app_ok;

static void record(char call)
{
    assert(call_count + 1 < sizeof(calls));
    calls[call_count++] = call;
    calls[call_count] = '\0';
}

static usb_update_result_t select_slot(const void **target, size_t *capacity)
{
    record('S');
    *target = &slot;
    *capacity = 100;
    return select_result;
}

static usb_update_result_t begin(const void *target, uintptr_t *handle)
{
    record('B');
    assert(target == &slot);
    if (begin_result == USB_UPDATE_OK) {
        *handle = 1;
    }
    return begin_result;
}

static usb_update_result_t write_data(uintptr_t handle, const uint8_t *data, size_t size)
{
    record('W');
    assert(handle == 1 && data && size);
    return write_result;
}

static bool extent(const void *target, size_t received)
{
    record('E');
    assert(target == &slot && received == 10);
    return extent_ok;
}

static usb_update_result_t end(uintptr_t handle)
{
    record('F');
    assert(handle == 1);
    return end_result;
}

static bool app(const void *target)
{
    record('V');
    assert(target == &slot);
    return app_ok;
}

static usb_update_result_t activate(const void *target)
{
    record('A');
    assert(target == &slot);
    return activate_result;
}

static void abort_upload(uintptr_t handle)
{
    record('X');
    assert(handle == 1);
}

static const usb_upload_flash_t flash = {
    .minimum_size = 8, .select = select_slot, .begin = begin, .write = write_data,
    .extent_valid = extent, .end = end, .app_valid = app, .activate = activate,
    .abort = abort_upload,
};
static usb_upload_t upload;
static const uint8_t length[] = {10, 0, 0, 0};
static const uint8_t data[10] = {0};

static void expect_calls(const char *expected)
{
    if (strcmp(calls, expected) != 0) {
        fprintf(stderr, "Expected calls %s, got %s\n", expected, calls);
    }
    assert(strcmp(calls, expected) == 0);
    call_count = 0;
    calls[0] = '\0';
}

static usb_update_result_t command(uint8_t cmd, const uint8_t *payload, size_t size)
{
    return usb_upload_execute(&upload, &flash, cmd, payload, size);
}

static void start(void)
{
    assert(command(USB_UPDATE_BEGIN, length, sizeof(length)) == USB_UPDATE_OK);
}

static void write_all(void)
{
    assert(command(USB_UPDATE_WRITE, data, sizeof(data)) == USB_UPDATE_OK);
}

static void assert_empty(void)
{
    assert(!upload.handle && !upload.target && !upload.validated && !upload.received && !upload.expected);
}

static usb_update_receive_t receive;
static uint8_t payload[USB_UPDATE_MAX_CHUNK];
static const uint8_t *input;
static size_t input_size;
static unsigned epoch;
static uint32_t tick;
static bool ready, suspend_on_read, restarting, reserved;
static uint8_t reply_command;
static usb_update_result_t reply_result;

static size_t read_input(void *buffer, size_t size)
{
    assert(ready);
    const size_t count = size < input_size ? size : input_size;
    if (count) {
        memcpy(buffer, input, count);
        input += count;
        input_size -= count;
        if (suspend_on_read) {
            // Complete a suspend/resume cycle inside the read.
            ++epoch;
        }
    }
    return count;
}

static void flush_input(void)
{
    record('C');
    input_size = 0;
}

static bool reserve(void)
{
    if (restarting) {
        return false;
    }
    reserved = true;
    return true;
}

static void release(void)
{
    reserved = false;
}

static bool host_ready(void) { return ready; }
static unsigned bus_epoch(void) { return epoch; }
static uint32_t current_tick(void) { return tick; }
static void status(void) { record('T'); }
static void restart(void) { record('Z'); }

static void reply(uint8_t command, usb_update_result_t result)
{
    record('R');
    reply_command = command;
    reply_result = result;
}

static const usb_update_io_t io = {
    .ready = host_ready, .epoch = bus_epoch, .tick = current_tick,
    .read = read_input, .flush = flush_input, .reserve_upload = reserve,
    .release_upload = release, .status = status, .reply = reply, .restart = restart,
};

static bool poll(void)
{
    return usb_update_receive_poll(&receive, &io, &flash, payload, 10);
}

static bool feed(const uint8_t *bytes, size_t size)
{
    assert(!input_size);
    input = bytes;
    input_size = size;
    const bool progress = poll();
    assert(!input_size);
    return progress;
}

#define FEED(...) feed((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

static void init_receive(uint32_t now)
{
    assert(!input_size);
    receive = (usb_update_receive_t){.last_data_tick = now};
    epoch = 0;
    tick = now;
    ready = true;
    suspend_on_read = restarting = reserved = false;
}

static void test_fragmented_upload(void)
{
    init_receive(1);
    assert(FEED(USB_UPDATE_BEGIN, 0));
    expect_calls("");
    assert(FEED(4, 0, 10));
    expect_calls("");
    assert(FEED(0, 0, 0));
    expect_calls("SBR");
    assert(reply_command == USB_UPDATE_BEGIN && reply_result == USB_UPDATE_OK && reserved);
    assert(FEED(USB_UPDATE_WRITE, 0, 10, 0, 1, 2, 3, 4, 5));
    expect_calls("");
    assert(FEED(6, 7, 8, 9, 10));
    expect_calls("WR");
    assert(memcmp(payload, (const uint8_t[]){1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 10) == 0);
    assert(FEED(USB_UPDATE_FINISH, 0, 0, 0));
    expect_calls("EFVR");
    assert(FEED(USB_UPDATE_ACTIVATE, 0, 0, 0));
    expect_calls("ARZ");
    assert(reply_command == USB_UPDATE_ACTIVATE && reply_result == USB_UPDATE_OK);
}

static void test_session_changes(void)
{
    init_receive(1);
    assert(FEED(USB_UPDATE_BEGIN, 0, 4, 0, 10, 0, 0, 0));
    expect_calls("SBR");
    assert(FEED(USB_UPDATE_WRITE, 0, 2, 0, 42));
    suspend_on_read = true;
    assert(FEED(43));
    expect_calls("");
    suspend_on_read = false;
    assert(!poll());
    expect_calls("X");
    assert(!reserved);
    assert(FEED(USB_UPDATE_STATUS, 0, 0, 0));
    expect_calls("T");

    assert(FEED(USB_UPDATE_BEGIN, 0, 4, 0, 10, 0, 0, 0));
    expect_calls("SBR");
    assert(FEED(USB_UPDATE_WRITE, 0));
    ready = false;
    assert(!poll());
    expect_calls("X");
    assert(!reserved);
    ready = true;
    assert(FEED(USB_UPDATE_STATUS, 0, 0, 0));
    expect_calls("T");
}

static void test_timeout(void)
{
    init_receive(UINT32_MAX - 8);
    assert(FEED(USB_UPDATE_BEGIN, 0, 4, 0, 10, 0, 0, 0));
    expect_calls("SBR");
    tick = UINT32_MAX - 4;
    assert(FEED(USB_UPDATE_WRITE, 0, 2, 0, 42));
    expect_calls("");
    tick = 4;
    assert(!poll());
    expect_calls("");
    assert(reserved);
    tick = 5;
    assert(!poll());
    expect_calls("X");
    assert(!reserved);
    assert(FEED(USB_UPDATE_STATUS, 0, 0, 0));
    expect_calls("T");
}

static void test_dispatch_errors(void)
{
    init_receive(1);
    restarting = true;
    assert(FEED(USB_UPDATE_BEGIN, 0, 4, 0, 10, 0, 0, 0));
    expect_calls("R");
    assert(reply_result == USB_UPDATE_NOT_READY && !reserved);
    restarting = false;
    assert(FEED(USB_UPDATE_BEGIN, 0, 4, 0, 10, 0, 0, 0));
    expect_calls("SBR");
    assert(FEED(USB_UPDATE_WRITE, 0, 1, 16, 99));
    expect_calls("CXR");
    assert(reply_result == USB_UPDATE_BAD_REQUEST && !reserved);
    assert(FEED(USB_UPDATE_WRITE, 0, 1, 0, 99));
    expect_calls("R");
    assert(reply_result == USB_UPDATE_BAD_SIZE && !reserved);
    assert(FEED(USB_UPDATE_STATUS, 0, 0, 0));
    expect_calls("T");
}

int main(void)
{
    extent_ok = app_ok = true;
    start();
    assert(command(USB_UPDATE_WRITE, data, 4) == USB_UPDATE_OK);
    assert(command(USB_UPDATE_WRITE, data, 6) == USB_UPDATE_OK);
    assert(command(USB_UPDATE_FINISH, NULL, 0) == USB_UPDATE_OK);
    assert(command(USB_UPDATE_ACTIVATE, NULL, 0) == USB_UPDATE_OK);
    expect_calls("SBWWEFVA");
    usb_upload_reset(&upload, &flash);
    assert_empty();

    start();
    write_all();
    usb_upload_reset(&upload, &flash); // Disconnect or timeout.
    assert_empty();
    assert(command(USB_UPDATE_ACTIVATE, NULL, 0) == USB_UPDATE_BAD_REQUEST);
    expect_calls("SBWX");

    const uint8_t too_small[] = {7, 0, 0, 0};
    const uint8_t too_large[] = {101, 0, 0, 0};
    assert(command(USB_UPDATE_BEGIN, length, 3) == USB_UPDATE_BAD_REQUEST);
    assert(command(USB_UPDATE_BEGIN, too_small, 4) == USB_UPDATE_BAD_SIZE);
    assert(command(USB_UPDATE_BEGIN, too_large, 4) == USB_UPDATE_BAD_SIZE);
    expect_calls("SS");

    select_result = USB_UPDATE_NOT_READY;
    assert(command(USB_UPDATE_BEGIN, length, 4) == USB_UPDATE_NOT_READY);
    select_result = USB_UPDATE_OK;
    begin_result = USB_UPDATE_FLASH_ERROR;
    assert(command(USB_UPDATE_BEGIN, length, 4) == USB_UPDATE_FLASH_ERROR);
    begin_result = USB_UPDATE_OK;
    assert_empty();
    expect_calls("SSB");

    start();
    write_result = USB_UPDATE_FLASH_ERROR;
    assert(command(USB_UPDATE_WRITE, data, 1) == USB_UPDATE_FLASH_ERROR);
    write_result = USB_UPDATE_OK;
    assert_empty();
    expect_calls("SBWX");

    start();
    assert(command(USB_UPDATE_WRITE, data, 11) == USB_UPDATE_BAD_SIZE);
    assert_empty();
    start();
    assert(command(USB_UPDATE_FINISH, NULL, 0) == USB_UPDATE_BAD_SIZE);
    assert_empty();
    expect_calls("SBXSBX");

    start();
    write_all();
    extent_ok = false;
    assert(command(USB_UPDATE_FINISH, NULL, 0) == USB_UPDATE_BAD_IMAGE);
    extent_ok = true;
    assert_empty();
    expect_calls("SBWEX");

    start();
    write_all();
    end_result = USB_UPDATE_BAD_IMAGE;
    assert(command(USB_UPDATE_FINISH, NULL, 0) == USB_UPDATE_BAD_IMAGE);
    end_result = USB_UPDATE_OK;
    assert_empty();
    expect_calls("SBWEF"); // end consumed the handle.

    start();
    write_all();
    app_ok = false;
    assert(command(USB_UPDATE_FINISH, NULL, 0) == USB_UPDATE_BAD_IMAGE);
    app_ok = true;
    assert_empty();
    expect_calls("SBWEFV");

    start();
    write_all();
    assert(command(USB_UPDATE_FINISH, NULL, 0) == USB_UPDATE_OK);
    activate_result = USB_UPDATE_FLASH_ERROR;
    assert(command(USB_UPDATE_ACTIVATE, NULL, 0) == USB_UPDATE_FLASH_ERROR);
    activate_result = USB_UPDATE_OK;
    assert_empty();
    expect_calls("SBWEFVA");

    start();
    start(); // A new begin aborts the previous handle.
    usb_upload_reset(&upload, &flash);
    expect_calls("SBXSBX");

    test_fragmented_upload();
    test_session_changes();
    test_timeout();
    test_dispatch_errors();
    puts("USB update receive scenarios passed");
    return 0;
}
