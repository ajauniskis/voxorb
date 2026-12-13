#include "audio_capture_input.h"

#include <stdatomic.h>
#include <string.h>

_Static_assert((AUDIO_CAPTURE_CAPACITY & (AUDIO_CAPTURE_CAPACITY - 1)) == 0,
               "Capture capacity must be a power of two");
_Static_assert(sizeof(audio_capture_frame_t) == 4, "Expected packed stereo PCM");

static audio_capture_frame_t buffer[AUDIO_CAPTURE_CAPACITY];
static atomic_uint read_position;
static atomic_uint write_position;
static atomic_uint underrun_frames;
static atomic_uint overrun_frames;
static atomic_uint read_failures;
static atomic_bool muted;
static atomic_uint output_peak;
static atomic_uint peak_revision;
static atomic_flag capture_lock = ATOMIC_FLAG_INIT;

static void capture_lock_acquire(void)
{
    while (atomic_flag_test_and_set_explicit(&capture_lock, memory_order_acquire)) {}
}

static void capture_lock_release(void)
{
    atomic_flag_clear_explicit(&capture_lock, memory_order_release);
}

bool audio_capture_is_muted(void)
{
    return atomic_load_explicit(&muted, memory_order_acquire);
}

void audio_capture_reset_peak(void)
{
    atomic_store_explicit(&output_peak, 0, memory_order_relaxed);
    atomic_fetch_add_explicit(&peak_revision, 1, memory_order_release);
}

unsigned audio_capture_peak_revision(void)
{
    return atomic_load_explicit(&peak_revision, memory_order_acquire);
}

unsigned audio_capture_take_peak(void)
{
    return atomic_exchange_explicit(&output_peak, 0, memory_order_relaxed);
}

static bool set_muted(bool value, bool discard_pending)
{
    capture_lock_acquire();
    const bool changed = audio_capture_is_muted() != value;
    if (changed || discard_pending) {
        audio_capture_reset_peak();
        atomic_store_explicit(&muted, value, memory_order_release);
        atomic_store_explicit(&read_position,
                              atomic_load_explicit(&write_position, memory_order_acquire),
                              memory_order_release);
    }
    capture_lock_release();
    return changed;
}

bool audio_capture_set_muted(bool value)
{
    return set_muted(value, false);
}

void audio_capture_reset_mute(void)
{
    set_muted(false, true);
}

void audio_capture_note_read_failure(void)
{
    atomic_fetch_add_explicit(&read_failures, 1, memory_order_relaxed);
}

void audio_capture_submit(const audio_capture_frame_t *frames, size_t count)
{
    capture_lock_acquire();
    if (audio_capture_is_muted()) {
        capture_lock_release();
        return;
    }
    const unsigned start = atomic_load_explicit(&write_position, memory_order_relaxed);
    const unsigned read = atomic_load_explicit(&read_position, memory_order_acquire);
    const size_t space = AUDIO_CAPTURE_CAPACITY - (start - read);
    const size_t accepted = count < space ? count : space;

    for (size_t i = 0; i < accepted; ++i) {
        buffer[(start + i) % AUDIO_CAPTURE_CAPACITY] = frames[i];
    }
    atomic_store_explicit(&write_position, start + accepted, memory_order_release);
    atomic_fetch_add_explicit(&overrun_frames, count - accepted, memory_order_relaxed);
    capture_lock_release();
}

static size_t audio_capture_read_unlocked(audio_capture_frame_t *frames, size_t count)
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

size_t audio_capture_read(audio_capture_frame_t *frames, size_t count)
{
    capture_lock_acquire();
    const size_t copied = audio_capture_read_unlocked(frames, count);
    capture_lock_release();
    return copied;
}

size_t audio_capture_read_mono(int16_t *samples, size_t count)
{
    capture_lock_acquire();
    if (audio_capture_is_muted()) {
        memset(samples, 0, count * sizeof(*samples));
        capture_lock_release();
        return 0;
    }
    size_t copied = 0;
    unsigned peak = 0;
    for (size_t i = 0; i < count; ++i) {
        audio_capture_frame_t frame;
        if (audio_capture_read_unlocked(&frame, 1) == 1) {
            const int32_t boosted = (((int32_t)frame.pcm[0] + frame.pcm[1]) / 2) * 4;
            samples[i] = boosted > INT16_MAX ? INT16_MAX : boosted < INT16_MIN ? INT16_MIN : boosted;
            const int sample = samples[i];
            const unsigned magnitude = sample < 0 ? -sample : sample;
            if (magnitude > peak) {
                peak = magnitude;
            }
            ++copied;
        } else {
            samples[i] = 0;
        }
    }
    unsigned previous_peak = atomic_load_explicit(&output_peak, memory_order_relaxed);
    while (peak > previous_peak &&
           !atomic_compare_exchange_weak_explicit(&output_peak, &previous_peak, peak,
                                                  memory_order_relaxed, memory_order_relaxed)) {}
    capture_lock_release();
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
