#pragma once

#include "audio_capture.h"

// Snapshot before starting a codec read. A queue reset invalidates that read.
unsigned audio_capture_input_generation(void);
// Single producer. Keeps queued frames and drops excess incoming frames.
void audio_capture_submit(const audio_capture_frame_t *frames, size_t count, unsigned generation);
void audio_capture_note_read_failure(void);

// Voice worker only. A stale generation cannot consume frames from the new stream.
size_t audio_capture_read_voice(audio_capture_frame_t *frames, size_t count, unsigned generation);
