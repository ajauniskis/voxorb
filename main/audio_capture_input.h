#pragma once

#include "audio_capture.h"

// Single producer. Keeps queued frames and drops excess incoming frames.
// Snapshot before the blocking codec read. A mute transition invalidates that read.
unsigned audio_capture_generation(void);
void audio_capture_submit(const audio_capture_frame_t *frames, size_t count, unsigned generation);
void audio_capture_note_read_failure(void);
