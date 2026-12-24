#include "voice.h"

#include <string.h>

static bool running;
#ifndef ESP_PLATFORM
static bool fail_start;
static int16_t pending[2];
static unsigned pending_count;
static int16_t ready[3];
static unsigned ready_count;
static unsigned ready_pos;
static int16_t last_16k;
static bool have_last_16k;

static int16_t saturate(int32_t sample)
{
    return sample > INT16_MAX ? INT16_MAX : sample < INT16_MIN ? INT16_MIN : (int16_t)sample;
}

static int16_t ns_process(int16_t sample)
{
    // Host stub: identity. This is not an ESP-SR listening test.
    return sample;
}

static void emit_16k(int16_t sample)
{
    sample = ns_process(sample);
    if (!have_last_16k) {
        ready[0] = ready[1] = ready[2] = sample;
    } else {
        const int32_t delta = (int32_t)sample - last_16k;
        ready[0] = last_16k;
        ready[1] = saturate(last_16k + delta / 3);
        ready[2] = saturate(last_16k + (2 * delta) / 3);
    }
    last_16k = sample;
    have_last_16k = true;
    ready_count = 3;
    ready_pos = 0;
}

static void push_slot0(int16_t sample)
{
    pending[pending_count++] = sample;
    if (pending_count < 3) {
        return;
    }
    const int16_t averaged = (int16_t)(((int32_t)pending[0] + pending[1] + pending[2]) / 3);
    pending_count = 0;
    emit_16k(averaged);
}

void voice_test_fail_start(bool fail)
{
    fail_start = fail;
}

void voice_render_mono(const audio_capture_frame_t *frames, size_t frames_copied, size_t count,
                       int16_t *samples)
{
    size_t produced = 0;
    size_t consumed = 0;
    while (produced < count) {
        if (ready_pos < ready_count) {
            samples[produced++] = saturate((int32_t)ready[ready_pos++] * 4);
            continue;
        }
        if (consumed >= frames_copied) {
            samples[produced++] = 0;
            continue;
        }
        push_slot0(frames[consumed++].pcm[0]);
    }
}
#endif

void voice_reset(void)
{
#ifndef ESP_PLATFORM
    pending_count = 0;
    ready_count = 0;
    ready_pos = 0;
    have_last_16k = false;
    last_16k = 0;
#endif
}

bool voice_start(void)
{
#ifndef ESP_PLATFORM
    if (fail_start) {
        running = false;
        return false;
    }
#endif
    voice_reset();
    running = true;
    return true;
}

void voice_stop(void)
{
    running = false;
    voice_reset();
}

bool voice_is_running(void)
{
    return running;
}
