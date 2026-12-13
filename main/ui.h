#pragma once

#include "sdkconfig.h"

// Starts the AMOLED and touch UI, which follows the USB connection state.
void ui_start(void);

// Call before reading PCM for a new USB microphone pull.
void ui_note_mic_pull(void);
void ui_reset_mic_stream(void);

#if CONFIG_VOXORB_USB_CDC_LOG
#include "lvgl.h"

bool ui_debug_tap(int x, int y);

// On success the caller frees image->data after sending the snapshot.
bool ui_debug_snapshot(lv_draw_buf_t *image);
#endif
