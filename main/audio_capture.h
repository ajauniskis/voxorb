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
typedef enum {
    AUDIO_CAPTURE_MODE_RAW = 0,
    AUDIO_CAPTURE_MODE_VOICE = 1,
} audio_capture_mode_t;

// Reads mono PCM at the selected volume, saturates to S16, and zero-fills underruns. Returns frames copied.
size_t audio_capture_read_mono(int16_t *samples, size_t count, int64_t pull_us);
// Requests Raw or Voice. Returns whether the request succeeded.
bool audio_capture_set_mode(audio_capture_mode_t mode);
audio_capture_mode_t audio_capture_mode(void);
// Runs Voice recovery from the audio control loop. May wait for workers to exit.
void audio_capture_maintain(int64_t now_us);
// Reads interleaved PCM slot samples with no downmix or digital gain. Returns frames copied.
size_t audio_capture_read_stereo(int16_t *samples, size_t count, int64_t pull_us);
typedef enum {
    MICROPHONE_STREAM_MOUNTED,
    MICROPHONE_STREAM_UNMOUNTED,
    MICROPHONE_STREAM_SUSPENDED,
    MICROPHONE_STREAM_RESUMED,
    MICROPHONE_STREAM_INTERFACE_SELECTED,
    MICROPHONE_STREAM_INTERFACE_DESELECTED,
} microphone_stream_event_t;

// Timestamps use the same monotonic clock as audio_capture_read_mono and audio_capture_read_stereo.
void audio_capture_usb_transition(microphone_stream_event_t event, int64_t now_us);
// A consistent snapshot of the latest completed 100 ms peak (0–32768) and its stream.
audio_capture_meter_t audio_capture_meter(int64_t now_us);
// Returns whether the effective state changed.
bool audio_capture_set_muted(bool muted);
void audio_capture_reset_muted(void);
bool audio_capture_is_muted(void);
audio_capture_stats_t audio_capture_stats(void);
// USB-stream underrun/overrun notes used by the Voice pull and Voice queues.
void audio_capture_note_stream_underrun(unsigned frames);
void audio_capture_note_stream_overrun(unsigned frames);

// Master capture volume in UAC units (1/256 dB). Zero dB preserves the 4x boost.
enum {
    AUDIO_CAPTURE_VOLUME_MIN = -50 * 256,
    AUDIO_CAPTURE_VOLUME_MAX = 0,
    AUDIO_CAPTURE_VOLUME_STEP = 256,
};
int16_t audio_capture_volume(void);
bool audio_capture_set_volume(int16_t volume);
