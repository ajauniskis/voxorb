#include <assert.h>

#include "audio_capture_input.h"

static void test_meter_windows(void)
{
    const audio_capture_frame_t input[] = {{{-10000, -10000}}, {{60, 40}}};
    int16_t mono[4800];

    audio_capture_set_usb_host_active(true, 1000);
    audio_capture_set_usb_interface_active(true, 2000);
    audio_capture_submit(input, 1);
    audio_capture_read_mono(mono, 4799, 3000);
    audio_capture_meter_t meter = audio_capture_meter(3000);
    assert(meter.streaming);
    assert(meter.completed_windows == 0);

    audio_capture_submit(input + 1, 1);
    audio_capture_read_mono(mono, 1, 4000);
    meter = audio_capture_meter(4000);
    assert(meter.completed_windows == 1);
    assert(meter.peak == 32768);
    assert(audio_capture_meter(5000).peak == 32768);

    audio_capture_submit(input + 1, 1);
    audio_capture_read_mono(mono, 4800, 100000);
    meter = audio_capture_meter(100000);
    assert(meter.completed_windows == 2);
    assert(meter.peak == 200);

    audio_capture_submit(input, 1);
    audio_capture_read_mono(mono, 4799, 200000);
    audio_capture_set_muted(true);
    meter = audio_capture_meter(200000);
    assert(meter.muted && meter.streaming);
    assert(meter.peak == 0 && meter.completed_windows == 0);

    audio_capture_read_mono(mono, 4800, 300000);
    audio_capture_set_muted(false);
    audio_capture_submit(input + 1, 1);
    audio_capture_read_mono(mono, 4799, 400000);
    assert(audio_capture_meter(400000).completed_windows == 0);
    audio_capture_read_mono(mono, 1, 401000);
    meter = audio_capture_meter(401000);
    assert(meter.completed_windows == 1);
    assert(meter.peak == 200);

    audio_capture_submit(input, 1);
    audio_capture_read_mono(mono, 4799, 500000);
    assert(audio_capture_meter(999999).streaming);
    meter = audio_capture_meter(1000000);
    assert(!meter.streaming && meter.peak == 0);
    audio_capture_submit(input + 1, 1);
    audio_capture_read_mono(mono, 4800, 1000001);
    meter = audio_capture_meter(1000001);
    assert(meter.streaming && meter.completed_windows == 1);
    assert(meter.peak == 200);
}

static void test_usb_lifecycle(void)
{
    int16_t mono[4800];

    audio_capture_set_usb_host_active(false, 2000000);
    audio_capture_read_mono(mono, 4800, 1999999);
    assert(!audio_capture_meter(2000000).streaming);

    audio_capture_set_usb_host_active(true, 2000001);
    audio_capture_read_mono(mono, 4800, 1999999);
    assert(!audio_capture_meter(2000001).streaming);
    audio_capture_read_mono(mono, 4800, 2000002);
    assert(audio_capture_meter(2000002).completed_windows == 1);

    audio_capture_set_usb_interface_active(false, 2000003);
    audio_capture_read_mono(mono, 4800, 2200000);
    assert(!audio_capture_meter(2500002).streaming);

    // Reconfiguration can leave the component's periodic input callback running.
    audio_capture_set_usb_host_active(true, 3000000);
    audio_capture_read_mono(mono, 4800, 3000001);
    assert(!audio_capture_meter(3000001).streaming);
    audio_capture_set_usb_interface_active(true, 3000002);
    audio_capture_read_mono(mono, 4800, 3000002);
    assert(!audio_capture_meter(3000002).streaming);
    assert(audio_capture_read_mono(mono, 0, 3000003) == 0);
    assert(!audio_capture_meter(3000003).streaming);
    audio_capture_read_mono(mono, 4800, 3000004);
    assert(audio_capture_meter(3000004).streaming);
}

static void test_ring_wraparound(void)
{
    audio_capture_frame_t incoming[AUDIO_CAPTURE_CAPACITY];
    audio_capture_frame_t outgoing[AUDIO_CAPTURE_CAPACITY];
    const audio_capture_frame_t refill[] = {
        {{-11, 11}}, {{-22, 22}}, {{-33, 33}}, {{-44, 44}},
    };
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY; ++i) {
        incoming[i] = (audio_capture_frame_t) {{(int16_t)i, -(int16_t)i}};
    }

    audio_capture_reset_muted();
    assert(audio_capture_set_muted(false));
    const unsigned overruns = audio_capture_stats().overrun_frames;
    audio_capture_submit(incoming, AUDIO_CAPTURE_CAPACITY);
    assert(audio_capture_read(outgoing, 3) == 3);
    audio_capture_submit(refill, 4);
    assert(audio_capture_stats().overrun_frames == overruns + 1);
    assert(audio_capture_read(outgoing, AUDIO_CAPTURE_CAPACITY) == AUDIO_CAPTURE_CAPACITY);
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY - 3; ++i) {
        assert(outgoing[i].pcm[0] == incoming[i + 3].pcm[0]);
        assert(outgoing[i].pcm[1] == incoming[i + 3].pcm[1]);
    }
    for (size_t i = 0; i < 3; ++i) {
        assert(outgoing[AUDIO_CAPTURE_CAPACITY - 3 + i].pcm[0] == refill[i].pcm[0]);
        assert(outgoing[AUDIO_CAPTURE_CAPACITY - 3 + i].pcm[1] == refill[i].pcm[1]);
    }
}

static void test_mono_partial_underrun(void)
{
    const audio_capture_frame_t input[] = {{{-10, -5}}, {{9, 15}}};
    int16_t mono[] = {99, 99, 99, 99};
    const unsigned underruns = audio_capture_stats().underrun_frames;

    audio_capture_submit(input, 2);
    assert(audio_capture_read_mono(mono, 4, 3500000) == 2);
    assert(mono[0] == -28 && mono[1] == 48);
    assert(mono[2] == 0 && mono[3] == 0);
    assert(audio_capture_stats().underrun_frames == underruns + 2);
}

static void test_new_stream_discards_old_audio(void)
{
    const audio_capture_frame_t old = {{1000, 1000}};
    const audio_capture_frame_t fresh = {{50, 50}};
    int16_t mono[2];

    audio_capture_set_usb_host_active(true, 4000000);
    audio_capture_set_usb_interface_active(false, 4000001);
    // Capture continues while the host has no active microphone interface.
    audio_capture_submit(&old, 1);
    audio_capture_set_usb_interface_active(true, 4000002);
    audio_capture_submit(&fresh, 1);
    assert(audio_capture_read_mono(mono, 2, 4000003) == 1);
    assert(mono[0] == 200 && mono[1] == 0);

    audio_capture_set_usb_host_active(false, 4000004);
    audio_capture_submit(&old, 1);
    // Resume can retain the active interface alternate setting.
    audio_capture_set_usb_host_active(true, 4000005);
    audio_capture_submit(&fresh, 1);
    assert(audio_capture_read_mono(mono, 2, 4000006) == 1);
    assert(mono[0] == 200 && mono[1] == 0);
}

static void test_late_callback_preserves_new_stream(void)
{
    const audio_capture_frame_t fresh = {{50, 50}};
    int16_t mono[1] = {99};
    audio_capture_set_usb_host_active(true, 5000000);
    audio_capture_set_usb_interface_active(true, 5000001);
    audio_capture_submit(&fresh, 1);
    assert(audio_capture_read_mono(mono, 1, 5000000) == 0);
    assert(mono[0] == 0);
    assert(audio_capture_read_mono(mono, 1, 5000002) == 1);
    assert(mono[0] == 200);
}

int main(void)
{
    const audio_capture_frame_t input[] = {
        {{-32768, 32767}}, {{1000, -500}}, {{10000, 10000}}, {{-10000, -10000}},
    };
    int16_t mono[4];
    audio_capture_submit(input, 4);
    assert(audio_capture_read_mono(mono, 4, 1) == 4);
    assert(mono[0] == 0);
    assert(mono[1] == 1000);
    assert(mono[2] == INT16_MAX);
    assert(mono[3] == INT16_MIN);

    audio_capture_submit(input, 4);
    assert(audio_capture_set_muted(true));
    assert(audio_capture_is_muted());
    assert(audio_capture_read_mono(mono, 4, 1) == 0);
    audio_capture_submit(input, 4);
    assert(!audio_capture_set_muted(true));
    assert(audio_capture_read_mono(mono, 4, 1) == 0);
    for (size_t i = 0; i < 4; ++i) assert(mono[i] == 0);
    assert(audio_capture_set_muted(false));
    assert(!audio_capture_is_muted());
    audio_capture_submit(input + 1, 1);
    assert(!audio_capture_set_muted(false));
    assert(audio_capture_read_mono(mono, 1, 1) == 1);
    assert(mono[0] == 1000);

    audio_capture_submit(input + 1, 1);
    audio_capture_reset_muted();
    assert(audio_capture_is_muted());
    audio_capture_submit(input + 1, 1);
    assert(audio_capture_set_muted(false));
    assert(audio_capture_read_mono(mono, 1, 1) == 0);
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

    test_meter_windows();
    test_usb_lifecycle();
    test_ring_wraparound();
    test_mono_partial_underrun();
    test_new_stream_discards_old_audio();
    test_late_callback_preserves_new_stream();
}
