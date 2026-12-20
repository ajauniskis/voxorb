#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Values are part of the USB update protocol.
typedef enum {
    USB_UPDATE_STATUS = 1,
    USB_UPDATE_BEGIN,
    USB_UPDATE_WRITE,
    USB_UPDATE_FINISH,
    USB_UPDATE_ACTIVATE,
} usb_update_command_t;

typedef enum {
    USB_UPDATE_OK,
    USB_UPDATE_BAD_REQUEST,
    USB_UPDATE_BAD_SIZE,
    USB_UPDATE_FLASH_ERROR,
    USB_UPDATE_BAD_IMAGE,
    USB_UPDATE_NOT_READY,
} usb_update_result_t;

// Flash operations for one inactive slot. end consumes the handle even on failure.
typedef struct {
    size_t minimum_size;
    usb_update_result_t (*select)(const void **target, size_t *capacity);
    usb_update_result_t (*begin)(const void *target, uintptr_t *handle);
    usb_update_result_t (*write)(uintptr_t handle, const uint8_t *data, size_t size);
    bool (*extent_valid)(const void *target, size_t received);
    usb_update_result_t (*end)(uintptr_t handle);
    bool (*app_valid)(const void *target);
    usb_update_result_t (*activate)(const void *target);
    void (*abort)(uintptr_t handle);
} usb_upload_flash_t;

typedef struct {
    const void *target;
    uintptr_t handle;
    size_t expected;
    size_t received;
    bool validated;
} usb_upload_t;

typedef struct {
    uint32_t epoch;
    uint32_t last_data_tick;
} usb_upload_session_t;

// Returns true when the caller must discard both the upload and partial frame.
// Tick subtraction also handles the device clock wrapping.
bool usb_upload_session_poll(usb_upload_session_t *session, bool mounted, uint32_t epoch,
                             uint32_t now_tick, uint32_t timeout_ticks);

// Only received bytes keep an upload alive.
void usb_upload_session_received(usb_upload_session_t *session, size_t bytes, uint32_t now_tick);

// Zero-initialize before use. Errors and session loss discard the current upload.
void usb_upload_reset(usb_upload_t *upload, const usb_upload_flash_t *flash);
usb_update_result_t usb_upload_execute(usb_upload_t *upload, const usb_upload_flash_t *flash,
                                       uint8_t command, const uint8_t *payload, size_t size);
