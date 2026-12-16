#pragma once

#include "usb_upload.h"

// scratch must remain valid for the upload task and hold one 4096-byte sector.
usb_upload_flash_t usb_upload_esp_flash(uint8_t *scratch);
