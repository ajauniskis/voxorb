#include "usb_upload.h"

void usb_upload_session_received(usb_upload_session_t *session, size_t bytes, uint32_t now_tick)
{
    if (bytes) {
        session->last_data_tick = now_tick;
    }
}

bool usb_upload_session_poll(usb_upload_session_t *session, bool mounted, uint32_t epoch,
                             uint32_t now_tick, uint32_t timeout_ticks)
{
    if (!mounted || epoch != session->epoch || now_tick - session->last_data_tick >= timeout_ticks) {
        session->epoch = epoch;
        session->last_data_tick = now_tick;
        return true;
    }
    return false;
}

void usb_upload_reset(usb_upload_t *upload, const usb_upload_flash_t *flash)
{
    if (upload->handle) {
        flash->abort(upload->handle);
    }
    *upload = (usb_upload_t){0};
}

static usb_update_result_t begin_upload(usb_upload_t *upload, const usb_upload_flash_t *flash,
                                       const uint8_t *payload, size_t size)
{
    usb_upload_reset(upload, flash);
    if (size != 4) {
        return USB_UPDATE_BAD_REQUEST;
    }
    size_t capacity = 0;
    usb_update_result_t result = flash->select(&upload->target, &capacity);
    if (result != USB_UPDATE_OK) {
        return result;
    }
    const uint32_t expected = (uint32_t)payload[0] | (uint32_t)payload[1] << 8 |
                              (uint32_t)payload[2] << 16 | (uint32_t)payload[3] << 24;
    if (expected < flash->minimum_size || expected > capacity) {
        return USB_UPDATE_BAD_SIZE;
    }
    result = flash->begin(upload->target, &upload->handle);
    if (result == USB_UPDATE_OK) {
        upload->expected = expected;
    }
    return result;
}

static usb_update_result_t write_chunk(usb_upload_t *upload, const usb_upload_flash_t *flash,
                                      const uint8_t *payload, size_t size)
{
    if (!upload->handle || !size || size > upload->expected - upload->received) {
        return USB_UPDATE_BAD_SIZE;
    }
    usb_update_result_t result = flash->write(upload->handle, payload, size);
    if (result == USB_UPDATE_OK) {
        upload->received += size;
    }
    return result;
}

static usb_update_result_t finish_upload(usb_upload_t *upload, const usb_upload_flash_t *flash)
{
    if (!upload->handle || upload->received != upload->expected) {
        return USB_UPDATE_BAD_SIZE;
    }
    if (!flash->extent_valid(upload->target, upload->received)) {
        return USB_UPDATE_BAD_IMAGE;
    }
    usb_update_result_t result = flash->end(upload->handle);
    upload->handle = 0; // end consumes the handle on success and failure.
    if (result != USB_UPDATE_OK) {
        return result;
    }
    if (!flash->app_valid(upload->target)) {
        return USB_UPDATE_BAD_IMAGE;
    }
    upload->validated = true;
    return USB_UPDATE_OK;
}

usb_update_result_t usb_upload_execute(usb_upload_t *upload, const usb_upload_flash_t *flash,
                                       uint8_t command, const uint8_t *payload, size_t size)
{
    usb_update_result_t result;
    switch (command) {
        case USB_UPDATE_BEGIN:
            result = begin_upload(upload, flash, payload, size);
            break;
        case USB_UPDATE_WRITE:
            result = write_chunk(upload, flash, payload, size);
            break;
        case USB_UPDATE_FINISH:
            result = size ? USB_UPDATE_BAD_REQUEST : finish_upload(upload, flash);
            break;
        case USB_UPDATE_ACTIVATE:
            result = !size && upload->validated ? flash->activate(upload->target) : USB_UPDATE_BAD_REQUEST;
            break;
        default:
            result = USB_UPDATE_BAD_REQUEST;
            break;
    }
    if (result != USB_UPDATE_OK) {
        usb_upload_reset(upload, flash);
    }
    return result;
}
