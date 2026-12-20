#include <assert.h>
#include <string.h>

#include "usb/usb_upload.h"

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
    assert_empty();
    expect_calls("SBWEFVA");

    start();
    start(); // A new begin aborts the previous handle.
    usb_upload_reset(&upload, &flash);
    expect_calls("SBXSBX");

    usb_upload_session_t session = {.epoch = 3, .last_data_tick = 100};
    start();
    assert(!usb_upload_session_poll(&session, true, 3, 109, 10));
    if (usb_upload_session_poll(&session, true, 4, 109, 10)) {
        usb_upload_reset(&upload, &flash);
    }
    assert_empty();
    assert(session.epoch == 4 && session.last_data_tick == 109);
    start();
    assert(!usb_upload_session_poll(&session, true, 4, 118, 10));
    assert(usb_upload_session_poll(&session, true, 4, 119, 10));
    usb_upload_reset(&upload, &flash);
    assert_empty();
    assert(usb_upload_session_poll(&session, false, 4, 120, 10));
    // Repeated empty reads must not extend an abandoned upload's deadline.
    usb_upload_session_received(&session, 0, 125);
    usb_upload_session_received(&session, 3, 126);
    usb_upload_session_received(&session, 0, 135);
    assert(!usb_upload_session_poll(&session, true, 4, 135, 10));
    assert(usb_upload_session_poll(&session, true, 4, 136, 10));
    session.last_data_tick = UINT32_MAX - 4;
    assert(!usb_upload_session_poll(&session, true, 4, 4, 10));
    assert(usb_upload_session_poll(&session, true, 4, 5, 10));
    expect_calls("SBXSBX");
    return 0;
}
