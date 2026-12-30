#pragma once

#include <assert.h>
#include <string.h>

#include "audio_capture_input.h"

typedef struct {
    const audio_capture_frame_t *samples;
    void (*during_read)(void);
} capture_source_t;

static int read_capture_source(void *context, audio_capture_frame_t *frames, size_t count)
{
    const capture_source_t *source = context;
    memcpy(frames, source->samples, count * sizeof(*frames));
    if (source->during_read) {
        source->during_read();
    }
    return 0;
}

static void submit_current(const audio_capture_frame_t *frames, size_t count)
{
    capture_source_t source = { .samples = frames };
    audio_capture_frame_t scratch[count];
    assert(audio_capture_read_input(read_capture_source, &source, scratch, count) == 0);
}
