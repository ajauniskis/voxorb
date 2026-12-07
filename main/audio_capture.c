#include "audio_capture_input.h"

#include <stdatomic.h>

_Static_assert((AUDIO_CAPTURE_CAPACITY & (AUDIO_CAPTURE_CAPACITY - 1)) == 0,
               "Capture capacity must be a power of two");
_Static_assert(sizeof(audio_capture_frame_t) == 4, "Expected packed stereo PCM");

static audio_capture_frame_t buffer[AUDIO_CAPTURE_CAPACITY];
static atomic_uint read_position;
static atomic_uint write_position;
static atomic_uint underrun_frames;
static atomic_uint overrun_frames;
static atomic_uint read_failures;

void audio_capture_note_read_failure(void)
{
    atomic_fetch_add_explicit(&read_failures, 1, memory_order_relaxed);
}

void audio_capture_submit(const audio_capture_frame_t *frames, size_t count)
{
    const unsigned start = atomic_load_explicit(&write_position, memory_order_relaxed);
    const unsigned read = atomic_load_explicit(&read_position, memory_order_acquire);
    const size_t space = AUDIO_CAPTURE_CAPACITY - (start - read);
    const size_t accepted = count < space ? count : space;

    for (size_t i = 0; i < accepted; ++i) {
        buffer[(start + i) % AUDIO_CAPTURE_CAPACITY] = frames[i];
    }
    atomic_store_explicit(&write_position, start + accepted, memory_order_release);
    atomic_fetch_add_explicit(&overrun_frames, count - accepted, memory_order_relaxed);
}

size_t audio_capture_read(audio_capture_frame_t *frames, size_t count)
{
    const unsigned start = atomic_load_explicit(&read_position, memory_order_relaxed);
    const unsigned write = atomic_load_explicit(&write_position, memory_order_acquire);
    const size_t available = write - start;
    const size_t copied = count < available ? count : available;

    for (size_t i = 0; i < copied; ++i) {
        frames[i] = buffer[(start + i) % AUDIO_CAPTURE_CAPACITY];
    }
    atomic_store_explicit(&read_position, start + copied, memory_order_release);
    atomic_fetch_add_explicit(&underrun_frames, count - copied, memory_order_relaxed);
    return copied;
}

size_t audio_capture_read_mono(int16_t *samples, size_t count)
{
    size_t copied = 0;
    for (size_t i = 0; i < count; ++i) {
        audio_capture_frame_t frame;
        if (audio_capture_read(&frame, 1) == 1) {
            const int32_t boosted = (((int32_t)frame.pcm[0] + frame.pcm[1]) / 2) * 4;
            samples[i] = boosted > INT16_MAX ? INT16_MAX : boosted < INT16_MIN ? INT16_MIN : boosted;
            ++copied;
        } else {
            samples[i] = 0;
        }
    }
    return copied;
}

audio_capture_stats_t audio_capture_stats(void)
{
    return (audio_capture_stats_t) {
        .underrun_frames = atomic_load_explicit(&underrun_frames, memory_order_relaxed),
        .overrun_frames = atomic_load_explicit(&overrun_frames, memory_order_relaxed),
        .read_failures = atomic_load_explicit(&read_failures, memory_order_relaxed),
    };
}
