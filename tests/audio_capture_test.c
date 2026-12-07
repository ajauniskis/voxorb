#include <assert.h>

#include "audio_capture_input.h"

int main(void)
{
    const audio_capture_frame_t input = {{-32768, 32767}};
    const audio_capture_frame_t second_input = {{1000, -500}};
    int16_t mono[2];
    audio_capture_submit(&input, 1);
    audio_capture_submit(&second_input, 1);
    assert(audio_capture_read_mono(mono, 2) == 2);
    assert(mono[0] == 0);
    assert(mono[1] == 250);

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
}
