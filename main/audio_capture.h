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

typedef struct {
    bool muted;
    bool streaming;
    unsigned peak;
    unsigned peak_generation;
    unsigned completed_windows;
} audio_capture_meter_t;

// Single consumer, nonblocking. Returns the number of frames copied.
size_t audio_capture_read(audio_capture_frame_t *frames, size_t count);
// Reads +12 dB mono averages, saturates to S16, and zero-fills underruns. Returns frames copied.
size_t audio_capture_read_mono(int16_t *samples, size_t count, int64_t pull_us);
// A suspended host can resume with the same alternate interface.
void audio_capture_set_usb_host_active(bool active, int64_t now_us);
void audio_capture_set_usb_interface_active(bool active, int64_t now_us);
// A consistent snapshot of the latest completed 100 ms peak (0–32768) and its stream.
audio_capture_meter_t audio_capture_meter(int64_t now_us);
// Returns whether the effective state changed.
bool audio_capture_set_muted(bool muted);
void audio_capture_reset_muted(void);
bool audio_capture_is_muted(void);
audio_capture_stats_t audio_capture_stats(void);
