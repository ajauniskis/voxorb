#pragma once

#include "audio_capture.h"

typedef int (*audio_capture_input_reader_t)(void *context, audio_capture_frame_t *frames, size_t count);

// Single producer in task context. The reader fills count frames on success (zero)
// and runs without the capture lock, even when USB capture is closed.
// Returns the reader's result. A reset during the read discards its audio.
int audio_capture_read_input(audio_capture_input_reader_t read_input, void *context,
                             audio_capture_frame_t *frames, size_t count);
