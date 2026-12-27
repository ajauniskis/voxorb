#include "audio_capture_input.h"
#include "voice.h"

#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#endif

enum {
    METER_WINDOW_FRAMES = AUDIO_CAPTURE_SAMPLE_RATE / 10,
    STREAM_TIMEOUT_US = 500 * 1000,
};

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
static atomic_int volume;
static atomic_int mode;
static pthread_mutex_t mode_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned input_generation;
static bool usb_host_awake;
static bool usb_interface_selected;
static int64_t usb_state_changed_us;
static int64_t last_pull_us;
static unsigned peak_window_frames;
static unsigned peak_window;
static unsigned completed_peak;
static unsigned completed_windows;
static unsigned peak_generation;

static void discard_queued_audio(void);

#ifdef ESP_PLATFORM
// The USB task can preempt capture and UI on the same core.
static portMUX_TYPE capture_lock = portMUX_INITIALIZER_UNLOCKED;
#else
static atomic_flag capture_lock = ATOMIC_FLAG_INIT;
#endif

static void capture_lock_acquire(void)
{
#ifdef ESP_PLATFORM
    portENTER_CRITICAL(&capture_lock);
#else
    while (atomic_flag_test_and_set_explicit(&capture_lock, memory_order_acquire)) {}
#endif
}

static void capture_lock_release(void)
{
#ifdef ESP_PLATFORM
    portEXIT_CRITICAL(&capture_lock);
#else
    atomic_flag_clear_explicit(&capture_lock, memory_order_release);
#endif
}

bool audio_capture_is_muted(void)
{
    return atomic_load_explicit(&muted, memory_order_acquire);
}

// Q14 coefficients for the 4x boost with 0 through 50 dB attenuation.
enum { OUTPUT_GAIN_SCALE = 1 << 14 };
static const int32_t output_gain[] = {
    65536, 58409, 52057, 46396, 41350, 36854, 32846, 29274, 26090, 23253,
    20724, 18471, 16462, 14672, 13076, 11654, 10387, 9257, 8250, 7353,
    6554, 5841, 5206, 4640, 4135, 3685, 3285, 2927, 2609, 2325,
    2072, 1847, 1646, 1467, 1308, 1165, 1039, 926, 825, 735,
    655, 584, 521, 464, 414, 369, 328, 293, 261, 233,
    207,
};
_Static_assert(sizeof(output_gain) / sizeof(*output_gain) ==
                   1 + (AUDIO_CAPTURE_VOLUME_MAX - AUDIO_CAPTURE_VOLUME_MIN) /
                           AUDIO_CAPTURE_VOLUME_STEP,
               "Expected one gain per supported volume");

int16_t audio_capture_volume(void)
{
    return atomic_load_explicit(&volume, memory_order_relaxed);
}

bool audio_capture_set_volume(int16_t value)
{
    if (value < AUDIO_CAPTURE_VOLUME_MIN || value > AUDIO_CAPTURE_VOLUME_MAX ||
        value % AUDIO_CAPTURE_VOLUME_STEP != 0) {
        return false;
    }
    atomic_store_explicit(&volume, value, memory_order_relaxed);
    return true;
}

static int16_t scale_output(int16_t sample, int32_t gain)
{
    const int32_t scaled = sample * gain / OUTPUT_GAIN_SCALE;
    return scaled > INT16_MAX ? INT16_MAX : scaled < INT16_MIN ? INT16_MIN : scaled;
}

audio_capture_mode_t audio_capture_mode(void)
{
    return atomic_load_explicit(&mode, memory_order_acquire) == AUDIO_CAPTURE_MODE_VOICE &&
                   voice_is_running()
               ? AUDIO_CAPTURE_MODE_VOICE
               : AUDIO_CAPTURE_MODE_RAW;
}

static bool set_mode(audio_capture_mode_t requested)
{
    if (requested == AUDIO_CAPTURE_MODE_VOICE) {
        if (atomic_load_explicit(&mode, memory_order_acquire) == AUDIO_CAPTURE_MODE_VOICE &&
            voice_is_running()) {
            return true;
        }
        if (!voice_start()) {
            atomic_store_explicit(&mode, AUDIO_CAPTURE_MODE_RAW, memory_order_release);
            return false;
        }
        capture_lock_acquire();
        atomic_store_explicit(&mode, AUDIO_CAPTURE_MODE_VOICE, memory_order_release);
        discard_queued_audio();
        capture_lock_release();
        return true;
    }
    capture_lock_acquire();
    const bool stop_voice =
        atomic_load_explicit(&mode, memory_order_acquire) == AUDIO_CAPTURE_MODE_VOICE ||
        voice_is_running();
    atomic_store_explicit(&mode, AUDIO_CAPTURE_MODE_RAW, memory_order_release);
    discard_queued_audio();
    capture_lock_release();
    if (stop_voice) {
        voice_stop();
    }
    return true;
}

bool audio_capture_set_mode(audio_capture_mode_t requested)
{
    pthread_mutex_lock(&mode_lock);
    const bool applied = set_mode(requested);
    pthread_mutex_unlock(&mode_lock);
    return applied;
}

void audio_capture_maintain(int64_t now_us)
{
    if (pthread_mutex_trylock(&mode_lock) != 0) {
        return;
    }
    const audio_capture_meter_t meter = audio_capture_meter(now_us);
    voice_maintain(now_us, meter.streaming && !meter.muted);
    pthread_mutex_unlock(&mode_lock);
}

static void reset_meter(void)
{
    peak_window_frames = 0;
    peak_window = 0;
    completed_peak = 0;
    completed_windows = 0;
    ++peak_generation;
}

static bool is_streaming(int64_t now_us)
{
    return last_pull_us && now_us - last_pull_us < STREAM_TIMEOUT_US;
}

// Called with the capture lock held. Invalidate a codec read that is still in flight
// so it cannot enqueue an old block after the discard.
static void discard_queued_audio(void)
{
    ++input_generation;
    atomic_store_explicit(&read_position,
                          atomic_load_explicit(&write_position, memory_order_acquire),
                          memory_order_release);
    voice_discard(input_generation);
}

void audio_capture_usb_transition(microphone_stream_event_t event, int64_t now_us)
{
    capture_lock_acquire();
    usb_state_changed_us = now_us;
    // Retire queued and in-flight work even when the meter lingers after close.
    discard_queued_audio();
    switch (event) {
        case MICROPHONE_STREAM_MOUNTED:
            usb_interface_selected = false;
            // fall through
        case MICROPHONE_STREAM_RESUMED:
            usb_host_awake = true;
            break;
        case MICROPHONE_STREAM_UNMOUNTED:
            usb_interface_selected = false;
            // fall through
        case MICROPHONE_STREAM_SUSPENDED:
            usb_host_awake = false;
            break;
        case MICROPHONE_STREAM_INTERFACE_SELECTED:
            usb_interface_selected = true;
            break;
        case MICROPHONE_STREAM_INTERFACE_DESELECTED:
            usb_interface_selected = false;
            // Let the meter's existing activity timeout handle a stopped pull.
            capture_lock_release();
            return;
    }
    last_pull_us = 0;
    reset_meter();
    capture_lock_release();
}

audio_capture_meter_t audio_capture_meter(int64_t now_us)
{
    capture_lock_acquire();
    const bool streaming = is_streaming(now_us);
    const audio_capture_meter_t meter = {
        .muted = audio_capture_is_muted(),
        .streaming = streaming,
        .peak = streaming ? completed_peak : 0,
        .peak_generation = peak_generation,
        .completed_windows = streaming ? completed_windows : 0,
    };
    capture_lock_release();
    return meter;
}

static bool set_muted(bool value, bool discard_pending)
{
    capture_lock_acquire();
    const bool changed = audio_capture_is_muted() != value;
    if (changed || discard_pending) {
        reset_meter();
        atomic_store_explicit(&muted, value, memory_order_release);
        discard_queued_audio();
    }
    capture_lock_release();
    return changed;
}

bool audio_capture_set_muted(bool value)
{
    return set_muted(value, false);
}

void audio_capture_reset_muted(void)
{
    set_muted(true, true);
}

void audio_capture_note_read_failure(void)
{
    atomic_fetch_add_explicit(&read_failures, 1, memory_order_relaxed);
}

unsigned audio_capture_input_generation(void)
{
    capture_lock_acquire();
    const unsigned generation = input_generation;
    capture_lock_release();
    return generation;
}

// The codec keeps draining I2S even when USB has no consumer.
static bool usb_stream_open(void)
{
    return usb_host_awake && usb_interface_selected;
}

void audio_capture_submit(const audio_capture_frame_t *frames, size_t count, unsigned generation)
{
    capture_lock_acquire();
    if (generation != input_generation || audio_capture_is_muted() || !usb_stream_open()) {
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
    if (accepted && audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE) {
        voice_input_ready();
    }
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
    return copied;
}

void audio_capture_note_stream_underrun(unsigned frames)
{
    atomic_fetch_add_explicit(&underrun_frames, frames, memory_order_relaxed);
}

void audio_capture_note_stream_overrun(unsigned frames)
{
    atomic_fetch_add_explicit(&overrun_frames, frames, memory_order_relaxed);
}

size_t audio_capture_read(audio_capture_frame_t *frames, size_t count)
{
    capture_lock_acquire();
    const size_t copied = audio_capture_read_unlocked(frames, count);
    capture_lock_release();
    return copied;
}

size_t audio_capture_read_voice(audio_capture_frame_t *frames, size_t count, unsigned generation)
{
    capture_lock_acquire();
    const size_t copied = generation == input_generation && audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE
                              ? audio_capture_read_unlocked(frames, count) : 0;
    capture_lock_release();
    return copied;
}

static void note_meter_sample(int sample)
{
    const unsigned magnitude = sample < 0 ? -sample : sample;
    if (magnitude > peak_window) {
        peak_window = magnitude;
    }
    if (++peak_window_frames == METER_WINDOW_FRAMES) {
        completed_peak = peak_window;
        ++completed_windows;
        peak_window = 0;
        peak_window_frames = 0;
    }
}

static bool usb_pull_ready(size_t count, size_t sample_count, int16_t *samples, int64_t pull_us,
                           bool *current_pull)
{
    // Polls that straddle a lifecycle change belong to the previous USB state.
    // They must not consume samples queued for the new stream either.
    if (usb_state_changed_us && pull_us <= usb_state_changed_us) {
        memset(samples, 0, sample_count * sizeof(*samples));
        return false;
    }
    // A late callback can arrive after suspend or alternate-setting close.
    if (!usb_stream_open()) {
        memset(samples, 0, sample_count * sizeof(*samples));
        return false;
    }
    *current_pull = pull_us > usb_state_changed_us && count;
    if (*current_pull) {
        if (!is_streaming(pull_us)) {
            reset_meter();
        }
        last_pull_us = pull_us;
    }
    if (audio_capture_is_muted()) {
        memset(samples, 0, sample_count * sizeof(*samples));
        return false;
    }
    return true;
}

size_t audio_capture_read_mono(int16_t *samples, size_t count, int64_t pull_us)
{
    capture_lock_acquire();
    bool current_pull = false;
    if (!usb_pull_ready(count, count, samples, pull_us, &current_pull)) {
        capture_lock_release();
        return 0;
    }
    const int32_t gain = output_gain[-audio_capture_volume() / AUDIO_CAPTURE_VOLUME_STEP];
    size_t copied = 0;
    if (audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE) {
        copied = voice_read_mono(samples, count);
        if (copied < count) {
            audio_capture_note_stream_underrun((unsigned)(count - copied));
        }
        for (size_t i = 0; i < count; ++i) {
            samples[i] = scale_output(samples[i], gain);
            if (current_pull) {
                note_meter_sample(samples[i]);
            }
        }
        capture_lock_release();
        return copied;
    }
    for (size_t i = 0; i < count; ++i) {
        audio_capture_frame_t frame;
        if (audio_capture_read_unlocked(&frame, 1) == 1) {
            const int16_t mono = ((int32_t)frame.pcm[0] + frame.pcm[1]) / 2;
            samples[i] = scale_output(mono, gain);
            ++copied;
        } else {
            samples[i] = 0;
        }
        if (current_pull) {
            note_meter_sample(samples[i]);
        }
    }
    if (copied < count) {
        audio_capture_note_stream_underrun((unsigned)(count - copied));
    }
    capture_lock_release();
    return copied;
}

size_t audio_capture_read_stereo(int16_t *samples, size_t count, int64_t pull_us)
{
    capture_lock_acquire();
    bool current_pull = false;
    if (!usb_pull_ready(count, count * 2, samples, pull_us, &current_pull)) {
        capture_lock_release();
        return 0;
    }
    size_t copied = 0;
    for (size_t i = 0; i < count; ++i) {
        audio_capture_frame_t frame;
        int16_t slot0 = 0;
        int16_t slot1 = 0;
        if (audio_capture_read_unlocked(&frame, 1) == 1) {
            slot0 = frame.pcm[0];
            slot1 = frame.pcm[1];
            ++copied;
        }
        samples[i * 2] = slot0;
        samples[i * 2 + 1] = slot1;
        if (current_pull) {
            const int peak0 = slot0 < 0 ? -slot0 : slot0;
            const int peak1 = slot1 < 0 ? -slot1 : slot1;
            note_meter_sample(peak0 > peak1 ? peak0 : peak1);
        }
    }
    if (copied < count) {
        audio_capture_note_stream_underrun((unsigned)(count - copied));
    }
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
