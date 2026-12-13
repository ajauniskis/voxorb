#include <assert.h>

#include "audio_capture_input.h"

int main(void)
{
    const audio_capture_frame_t input[] = {
        {{-32768, 32767}}, {{1000, -500}}, {{10000, 10000}}, {{-10000, -10000}},
    };
    int16_t mono[4];
    audio_capture_submit(input, 4);
    assert(audio_capture_read_mono(mono, 4) == 4);
    assert(mono[0] == 0);
    assert(mono[1] == 1000);
    assert(mono[2] == INT16_MAX);
    assert(mono[3] == INT16_MIN);
    assert(audio_capture_take_peak() == 32768);
    assert(audio_capture_take_peak() == 0);

    audio_capture_submit(input, 4);
    assert(audio_capture_set_muted(true));
    assert(audio_capture_is_muted());
    assert(audio_capture_read_mono(mono, 4) == 0);
    audio_capture_submit(input, 4);
    assert(!audio_capture_set_muted(true));
    assert(audio_capture_read_mono(mono, 4) == 0);
    for (size_t i = 0; i < 4; ++i) assert(mono[i] == 0);
    assert(audio_capture_set_muted(false));
    assert(!audio_capture_is_muted());
    audio_capture_submit(input + 1, 1);
    assert(!audio_capture_set_muted(false));
    assert(audio_capture_read_mono(mono, 1) == 1);
    assert(mono[0] == 1000);

    audio_capture_submit(input + 1, 1);
    audio_capture_reset_mute();
    assert(!audio_capture_is_muted());
    assert(audio_capture_read_mono(mono, 1) == 0);
    assert(mono[0] == 0);
    audio_capture_frame_t incoming[AUDIO_CAPTURE_CAPACITY + 1];
    audio_capture_frame_t outgoing[AUDIO_CAPTURE_CAPACITY + 1];
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY + 1; ++i) {
        incoming[i] = (audio_capture_frame_t) {{(int16_t) i, -(int16_t) i}};
    }

    assert(audio_capture_stats().read_failures == 0);
    audio_capture_note_read_failure();
    audio_capture_submit(incoming, AUDIO_CAPTURE_CAPACITY + 1);
    assert(audio_capture_read(outgoing, AUDIO_CAPTURE_CAPACITY + 1) == AUDIO_CAPTURE_CAPACITY);
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY; ++i) {
        assert(outgoing[i].pcm[0] == incoming[i].pcm[0]);
        assert(outgoing[i].pcm[1] == incoming[i].pcm[1]);
    }
    const audio_capture_stats_t stats = audio_capture_stats();
    assert(stats.underrun_frames == 2);
    assert(stats.overrun_frames == 1);
    assert(stats.read_failures == 1);

    const audio_capture_frame_t meter_input[] = {{{-200, -300}}, {{60, 40}}};
    audio_capture_submit(meter_input, 2);
    assert(audio_capture_read_mono(mono, 1) == 1);
    assert(audio_capture_read_mono(mono, 1) == 1);
    assert(audio_capture_take_peak() == 1000);

    audio_capture_submit(meter_input, 1);
    assert(audio_capture_read_mono(mono, 1) == 1);
    audio_capture_set_muted(true);
    audio_capture_set_muted(false);
    audio_capture_submit(meter_input + 1, 1);
    assert(audio_capture_read_mono(mono, 1) == 1);
    assert(audio_capture_take_peak() == 200);

    audio_capture_submit(meter_input, 1);
    assert(audio_capture_read_mono(mono, 1) == 1);
    audio_capture_reset_peak();
    assert(audio_capture_take_peak() == 0);
}
