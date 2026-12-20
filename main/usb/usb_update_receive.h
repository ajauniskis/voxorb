#pragma once

#include "usb_upload.h"

enum { USB_UPDATE_MAX_CHUNK = 4096 };

typedef struct {
    bool (*ready)(void);
    unsigned (*epoch)(void);
    uint32_t (*tick)(void);
    // Nonblocking. Returns the bytes read, up to size.
    size_t (*read)(void *buffer, size_t size);
    void (*flush)(void);
    bool (*reserve_upload)(void);
    void (*release_upload)(void);
    void (*status)(void);
    void (*reply)(uint8_t command, usb_update_result_t result);
    void (*restart)(void);
} usb_update_io_t;

typedef struct {
    usb_upload_t upload;
    unsigned epoch;
    uint32_t last_data_tick;
    uint8_t header[4];
    size_t header_size;
    size_t payload_size;
} usb_update_receive_t;

// Poll from one task with the same payload buffer across calls. Returns false
// when the task should yield before polling again.
bool usb_update_receive_poll(usb_update_receive_t *receive, const usb_update_io_t *io,
                             const usb_upload_flash_t *flash,
                             uint8_t payload[USB_UPDATE_MAX_CHUNK], uint32_t timeout_ticks);
