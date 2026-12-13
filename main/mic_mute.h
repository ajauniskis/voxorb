#pragma once

#include <stdbool.h>

#include "esp_codec_dev.h"

// Initialize before the USB and touchscreen controls start.
void mic_mute_init(void);
// Open the optional speaker with the microphone's I2S format before its capture task starts.
void mic_mute_start_speaker(esp_codec_dev_sample_info_t *format);
void mic_mute_set(bool muted);
void mic_mute_toggle(void);
void mic_mute_wait_for_host(void);
bool mic_mute_is_waiting(void);
void mic_mute_notify_host(void);
