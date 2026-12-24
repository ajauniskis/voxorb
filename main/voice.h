#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_capture.h"

// Host tests stub NS as identity. Device builds run ESP-SR while Voice is active.
bool voice_start(void);
void voice_stop(void);
void voice_reset(void);
bool voice_is_running(void);
void voice_poll(void);

#ifdef ESP_PLATFORM
size_t voice_read_mono(int16_t *samples, size_t count);
unsigned voice_latency_us(void);
#else
// Renders one USB pull from already-copied stereo frames. Host-only synchronous path.
size_t voice_render_mono(const audio_capture_frame_t *frames, size_t frames_copied, size_t count,
                         int16_t *samples);
void voice_test_fail_start(bool fail);
void voice_test_fail_runtime(void);
#endif
