#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

enum {
    AUDIO_CAPTURE_SAMPLE_RATE = 48000,
    AUDIO_CAPTURE_CAPACITY = 2048,
};

typedef struct {
    int16_t pcm[2];
} audio_capture_frame_t;

typedef struct {
    unsigned underrun_frames;
    unsigned overrun_frames;
    unsigned read_failures;
} audio_capture_stats_t;

// Single consumer, nonblocking. Returns the number of frames copied.
size_t audio_capture_read(audio_capture_frame_t *frames, size_t count);
// Reads +12 dB mono averages, saturates to S16, zero-fills underruns; returns frames copied.
size_t audio_capture_read_mono(int16_t *samples, size_t count);
// Peak of final mono samples since the last take or reset, in the range [0, 32768].
unsigned audio_capture_take_peak(void);
// The USB reader calls this before the first read of a new stream.
void audio_capture_reset_peak(void);
unsigned audio_capture_peak_revision(void);
// Returns whether the effective state changed.
bool audio_capture_set_muted(bool muted);
void audio_capture_reset_mute(void);
bool audio_capture_is_muted(void);
audio_capture_stats_t audio_capture_stats(void);
