#include "usb_update_receive.h"

static void clear_frame(usb_update_receive_t *receive)
{
    receive->header_size = 0;
    receive->payload_size = 0;
}

static void reset_upload(usb_update_receive_t *receive, const usb_update_io_t *io,
                         const usb_upload_flash_t *flash)
{
    clear_frame(receive);
    usb_upload_reset(&receive->upload, flash);
    io->release_upload();
}

static size_t read_progress(usb_update_receive_t *receive, const usb_update_io_t *io,
                            void *buffer, size_t size)
{
    const size_t count = io->read(buffer, size);
    if (count) {
        receive->last_data_tick = io->tick();
    }
    return count;
}

bool usb_update_receive_poll(usb_update_receive_t *receive, const usb_update_io_t *io,
                             const usb_upload_flash_t *flash,
                             uint8_t payload[USB_UPDATE_MAX_CHUNK], uint32_t timeout_ticks)
{
    const unsigned epoch = io->epoch();
    const bool ready = io->ready();
    const uint32_t now = io->tick();
    if (!ready || epoch != receive->epoch || now - receive->last_data_tick >= timeout_ticks) {
        reset_upload(receive, io, flash);
        receive->epoch = epoch;
        receive->last_data_tick = now;
    }
    if (!ready) {
        return false;
    }

    if (receive->header_size < sizeof(receive->header)) {
        const size_t count = read_progress(receive, io, receive->header + receive->header_size,
                                           sizeof(receive->header) - receive->header_size);
        receive->header_size += count;
        if (receive->header_size < sizeof(receive->header)) {
            return count != 0;
        }
    }

    // Requests use the same four-byte little-endian header as replies.
    const uint8_t command = receive->header[0];
    const uint16_t size = (uint16_t)receive->header[2] | (uint16_t)receive->header[3] << 8;
    const bool malformed = receive->header[1] || size > USB_UPDATE_MAX_CHUNK;
    if (!malformed && receive->payload_size < size) {
        const size_t count = read_progress(receive, io, payload + receive->payload_size,
                                           size - receive->payload_size);
        receive->payload_size += count;
        if (receive->payload_size < size) {
            return count != 0;
        }
    }

    // A session change during a read invalidates even a complete frame. Reset
    // on the next poll so the frame and upload are discarded together.
    if (!io->ready() || receive->epoch != io->epoch()) {
        return true;
    }

    clear_frame(receive);
    if (malformed) {
        io->flush();
        reset_upload(receive, io, flash);
        io->reply(command, USB_UPDATE_BAD_REQUEST);
    } else if (command == USB_UPDATE_STATUS && size == 0) {
        io->status();
    } else if (!io->reserve_upload()) {
        io->reply(command, USB_UPDATE_NOT_READY);
    } else {
        const usb_update_result_t result = usb_upload_execute(&receive->upload, flash, command,
                                                              payload, size);
        if (result != USB_UPDATE_OK) {
            // usb_upload_execute has already discarded the failed upload.
            io->release_upload();
        }
        io->reply(command, result);
        if (command == USB_UPDATE_ACTIVATE && result == USB_UPDATE_OK) {
            io->restart();
        }
    }
    return true;
}
