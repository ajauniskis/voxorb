#pragma once

#include <stdbool.h>

// Initialize before the USB and touchscreen controls start.
void mic_mute_init(void);
// Start the optional speaker after opening the microphone on the shared I2S bus.
void mic_mute_start_speaker(void);
void mic_mute_set(bool muted);
void mic_mute_toggle(void);
void mic_mute_reset(void);
