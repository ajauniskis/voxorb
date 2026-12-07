#pragma once

#include "audio_capture.h"

// Single producer. Keeps queued frames and drops excess incoming frames.
void audio_capture_submit(const audio_capture_frame_t *frames, size_t count);
