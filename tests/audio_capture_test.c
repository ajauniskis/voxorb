#include <assert.h>
#include <string.h>

#include "capture_source.h"
#include "mic_volume.h"
#include "voice.h"

static void test_meter_windows(void)
{
    const audio_capture_frame_t input[] = {{{-10000, -10000}}, {{60, 40}}};
    int16_t mono[4800];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 1000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 2000);
    submit_current(input, 1);
    audio_capture_read_mono(mono, 4799, 3000);
    audio_capture_meter_t meter = audio_capture_meter(3000);
    assert(meter.streaming);
    assert(meter.completed_windows == 0);

    submit_current(input + 1, 1);
    audio_capture_read_mono(mono, 1, 4000);
    meter = audio_capture_meter(4000);
    assert(meter.completed_windows == 1);
    assert(meter.peak == 32768);
    assert(audio_capture_meter(5000).peak == 32768);

    submit_current(input + 1, 1);
    audio_capture_read_mono(mono, 4800, 100000);
    meter = audio_capture_meter(100000);
    assert(meter.completed_windows == 2);
    assert(meter.peak == 200);

    submit_current(input, 1);
    audio_capture_read_mono(mono, 4799, 200000);
    audio_capture_set_muted(true);
    meter = audio_capture_meter(200000);
    assert(meter.muted && meter.streaming);
    assert(meter.peak == 0 && meter.completed_windows == 0);

    audio_capture_read_mono(mono, 4800, 300000);
    audio_capture_set_muted(false);
    submit_current(input + 1, 1);
    audio_capture_read_mono(mono, 4799, 400000);
    assert(audio_capture_meter(400000).completed_windows == 0);
    audio_capture_read_mono(mono, 1, 401000);
    meter = audio_capture_meter(401000);
    assert(meter.completed_windows == 1);
    assert(meter.peak == 200);

    submit_current(input, 1);
    audio_capture_read_mono(mono, 4799, 500000);
    assert(audio_capture_meter(999999).streaming);
    meter = audio_capture_meter(1000000);
    assert(!meter.streaming && meter.peak == 0);
    submit_current(input + 1, 1);
    audio_capture_read_mono(mono, 4800, 1000001);
    meter = audio_capture_meter(1000001);
    assert(meter.streaming && meter.completed_windows == 1);
    assert(meter.peak == 200);
}

static void test_ring_wraparound(void)
{
    audio_capture_frame_t incoming[AUDIO_CAPTURE_CAPACITY];
    int16_t outgoing[2 * AUDIO_CAPTURE_CAPACITY];
    const audio_capture_frame_t refill[] = {
        {{-11, 11}}, {{-22, 22}}, {{-33, 33}}, {{-44, 44}},
    };
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY; ++i) {
        incoming[i] = (audio_capture_frame_t) {{(int16_t)i, -(int16_t)i}};
    }

    audio_capture_reset_muted();
    assert(audio_capture_set_muted(false));
    const unsigned overruns = audio_capture_stats().overrun_frames;
    submit_current(incoming, AUDIO_CAPTURE_CAPACITY);
    assert(audio_capture_read_stereo(outgoing, 3, 1100000) == 3);
    submit_current(refill, 4);
    assert(audio_capture_stats().overrun_frames == overruns + 1);
    assert(audio_capture_read_stereo(outgoing, AUDIO_CAPTURE_CAPACITY, 1100001) == AUDIO_CAPTURE_CAPACITY);
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY - 3; ++i) {
        assert(outgoing[2 * i] == incoming[i + 3].pcm[0]);
        assert(outgoing[2 * i + 1] == incoming[i + 3].pcm[1]);
    }
    for (size_t i = 0; i < 3; ++i) {
        const size_t frame = AUDIO_CAPTURE_CAPACITY - 3 + i;
        assert(outgoing[2 * frame] == refill[i].pcm[0]);
        assert(outgoing[2 * frame + 1] == refill[i].pcm[1]);
    }
}

static void test_mono_partial_underrun(void)
{
    const audio_capture_frame_t input[] = {{{-10, -5}}, {{9, 15}}};
    int16_t mono[] = {99, 99, 99, 99};
    const unsigned underruns = audio_capture_stats().underrun_frames;

    submit_current(input, 2);
    assert(audio_capture_read_mono(mono, 4, 3500000) == 2);
    assert(mono[0] == -28 && mono[1] == 48);
    assert(mono[2] == 0 && mono[3] == 0);
    assert(audio_capture_stats().underrun_frames == underruns + 2);
}

static void test_raw_volume_attenuates_before_clamp(void)
{
    const audio_capture_frame_t input[] = {{{10000, 10000}}, {{-10000, -10000}}};
    int16_t mono[2];

    assert(audio_capture_volume() == 0);
    assert(audio_capture_set_volume(-20 * 256));
    submit_current(input, 2);
    assert(audio_capture_read_mono(mono, 2, 3600000) == 2);
    assert(mono[0] == 4000 && mono[1] == -4000);
    assert(audio_capture_set_volume(0));
}

static void test_mic_volume_requests(void)
{
    uint8_t get[] = {0xa1, 2, 0, 2, 0, 2, 8, 0};
    uint8_t set[] = {0x21, 1, 0, 2, 0, 2, 2, 0};
    uint8_t response[8];
    const uint8_t range[] = {1, 0, 0, 0xce, 0, 0, 0, 1};
    const uint8_t minus_twenty[] = {0, 0xec};
    const uint8_t full[] = {0, 0};

    assert(mic_volume_get(get, response) == sizeof(range));
    assert(memcmp(response, range, sizeof(range)) == 0);

    audio_capture_set_muted(true);
    assert(mic_volume_set(set, minus_twenty));
    get[1] = 1;
    get[6] = 2;
    assert(mic_volume_get(get, response) == sizeof(minus_twenty));
    assert(memcmp(response, minus_twenty, sizeof(minus_twenty)) == 0);

    const uint8_t invalid[][2] = {{0, 1}, {0, 0xcd}, {255, 0xff}, {0, 0x80}};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        assert(!mic_volume_set(set, invalid[i]));
    }
    const uint8_t invalid_setup[] = {0x22, 2, 1, 3, 1, 3, 1, 1};
    for (size_t i = 0; i < sizeof(set); ++i) {
        const uint8_t original = set[i];
        set[i] = invalid_setup[i];
        assert(!mic_volume_set(set, full));
        set[i] = original;
    }
    assert(!mic_volume_set(set, NULL));
    get[2] = 1;
    assert(mic_volume_get(get, response) == 0);
    get[2] = 0;
    assert(mic_volume_get(get, response) == sizeof(minus_twenty));
    assert(memcmp(response, minus_twenty, sizeof(minus_twenty)) == 0);
    assert(audio_capture_is_muted());
    assert(mic_volume_set(set, full));
    audio_capture_set_muted(false);
}

static void test_voice_volume_applies_to_queued_samples(void)
{
    const audio_capture_frame_t input[] = {{{12000, 0}}, {{12000, 0}}, {{12000, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 11000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 11000001);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    submit_current(input, 2);
    voice_test_step(11000002, NULL, NULL);
    assert(audio_capture_read_mono(mono, 2, 11000002) == 0);
    submit_current(&input[2], 1);
    voice_test_step(11000003, NULL, NULL);
    assert(audio_capture_read_mono(mono, 1, 11000003) == 1);
    assert(mono[0] == INT16_MAX);
    assert(audio_capture_set_volume(-20 * 256));
    assert(audio_capture_read_mono(mono, 2, 11000004) == 2);
    assert(mono[0] == 4800 && mono[1] == 4800);

    audio_capture_usb_transition(MICROPHONE_STREAM_UNMOUNTED, 11000005);
    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 11000006);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 11000007);
    assert(audio_capture_volume() == -20 * 256);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
    submit_current(input, 1);
    assert(audio_capture_read_mono(mono, 1, 11000008) == 1);
    assert(mono[0] == 2400);
    assert(audio_capture_set_volume(0));
}

static void test_raw_volume_survives_stream_lifecycle(void)
{
    const audio_capture_frame_t input = {{10000, 10000}};
    int16_t mono;

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 12000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 12000001);
    assert(audio_capture_set_volume(-20 * 256));
    audio_capture_usb_transition(MICROPHONE_STREAM_SUSPENDED, 12000002);
    audio_capture_usb_transition(MICROPHONE_STREAM_RESUMED, 12000003);
    submit_current(&input, 1);
    assert(audio_capture_read_mono(&mono, 1, 12000004) == 1 && mono == 4000);

    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_DESELECTED, 12000005);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 12000006);
    submit_current(&input, 1);
    assert(audio_capture_read_mono(&mono, 1, 12000007) == 1 && mono == 4000);

    assert(audio_capture_set_muted(true));
    assert(audio_capture_set_volume(-40 * 256));
    submit_current(&input, 1);
    assert(audio_capture_read_mono(&mono, 1, 12000008) == 0 && mono == 0);
    assert(audio_capture_set_muted(false));
    submit_current(&input, 1);
    assert(audio_capture_read_mono(&mono, 1, 12000009) == 1 && mono == 399);
    assert(audio_capture_set_volume(0));
}

static void assert_idle_capture(void)
{
    static const audio_capture_frame_t block[AUDIO_CAPTURE_CAPACITY + 1];
    const unsigned before = audio_capture_stats().overrun_frames;
    submit_current(block, AUDIO_CAPTURE_CAPACITY + 1);
    assert(audio_capture_stats().overrun_frames == before);
}

static void suspend_during_fetch(void)
{
    audio_capture_usb_transition(MICROPHONE_STREAM_SUSPENDED, 17000005);
}

static void test_idle_capture_drops_codec_input(void)
{
    audio_capture_set_muted(false);
    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 17000000);
    assert_idle_capture();
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 17000001);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_DESELECTED, 17000002);
    assert_idle_capture();

    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 17000003);
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    submit_current(input, 3);
    voice_test_step(17000004, NULL, suspend_during_fetch);
    int16_t mono[3];
    assert(audio_capture_read_mono(mono, 3, 17000006) == 0);
    assert(mono[0] == 0 && mono[1] == 0 && mono[2] == 0);
    assert_idle_capture();
    audio_capture_usb_transition(MICROPHONE_STREAM_RESUMED, 17000006);
    audio_capture_usb_transition(MICROPHONE_STREAM_UNMOUNTED, 17000007);
    assert_idle_capture();
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_inactive_usb_pulls_return_silence(void)
{
    const audio_capture_frame_t frame = {{100, 100}};
    int16_t mono = 99, stereo[2] = {99, 99};

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 16000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 16000001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
    submit_current(&frame, 1);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_DESELECTED, 16000002);
    assert(audio_capture_read_mono(&mono, 1, 16000003) == 0 && mono == 0);
    assert(audio_capture_read_stereo(stereo, 1, 16000004) == 0);
    assert(stereo[0] == 0 && stereo[1] == 0);
    assert(!audio_capture_meter(16000004).streaming);

    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 16000005);
    audio_capture_usb_transition(MICROPHONE_STREAM_SUSPENDED, 16000006);
    submit_current(&frame, 1);
    mono = 99;
    assert(audio_capture_read_mono(&mono, 1, 16000007) == 0 && mono == 0);
    audio_capture_usb_transition(MICROPHONE_STREAM_RESUMED, 16000008);
    submit_current(&frame, 1);
    assert(audio_capture_read_mono(&mono, 1, 16000009) == 1 && mono == 400);
}

static void test_stereo_raw_slots(void);
static void test_voice_mono_from_slot0(void);
static void test_voice_output_burst(void);
static void test_voice_mute_zeros(void);
static void test_voice_failure_falls_back_to_raw(void);
static void test_voice_runtime_fallback_reads_raw(void);
static void test_voice_stall_falls_back_to_raw(void);
static void test_voice_usb_reselect_drops_leftovers(void);
static void test_voice_reset_waits_for_fresh_input(void);
static void test_voice_mute_drops_leftovers(void);
static void test_voice_usb_underrun_counts_zero_fill(void);
static void test_voice_feed_does_not_count_usb_underrun(void);

static void toggle_mute(void)
{
    assert(audio_capture_set_muted(true));
    assert(audio_capture_set_muted(false));
}

static void reopen_during_codec_read(void)
{
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_DESELECTED, 5000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 5000001);
}

static int fail_codec_read(void *context, audio_capture_frame_t *frames, size_t count)
{
    (void)context;
    assert(count == 1);
    frames[0] = (audio_capture_frame_t){{999, 999}};
    return -1;
}

static void test_in_flight_codec_reads(void)
{
    const audio_capture_frame_t stale = {{100, 100}};
    const audio_capture_frame_t fresh = {{200, 200}};
    capture_source_t source = { .samples = &stale, .during_read = toggle_mute };
    audio_capture_frame_t scratch;
    int16_t mono[2];

    assert(audio_capture_read_input(read_capture_source, &source, &scratch, 1) == 0);
    submit_current(&fresh, 1);
    assert(audio_capture_read_mono(mono, 2, 4000001) == 1);
    assert(mono[0] == 800 && mono[1] == 0);

    source.during_read = reopen_during_codec_read;
    assert(audio_capture_read_input(read_capture_source, &source, &scratch, 1) == 0);
    submit_current(&fresh, 1);
    assert(audio_capture_read_mono(mono, 2, 5000002) == 1);
    assert(mono[0] == 800 && mono[1] == 0);

    const unsigned failures = audio_capture_stats().read_failures;
    assert(audio_capture_read_input(fail_codec_read, NULL, &scratch, 1) == -1);
    assert(audio_capture_stats().read_failures == failures + 1);
    assert(audio_capture_read_mono(mono, 1, 5000003) == 0 && mono[0] == 0);
}

int main(void)
{
    const audio_capture_frame_t input[] = {
        {{-32768, 32767}}, {{1000, -500}}, {{10000, 10000}}, {{-10000, -10000}},
    };
    int16_t mono[4];
    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 0);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 0);
    submit_current(input, 4);
    assert(audio_capture_read_mono(mono, 4, 1) == 4);
    assert(mono[0] == 0);
    assert(mono[1] == 1000);
    assert(mono[2] == INT16_MAX);
    assert(mono[3] == INT16_MIN);

    submit_current(input, 4);
    assert(audio_capture_set_muted(true));
    assert(audio_capture_is_muted());
    assert(audio_capture_read_mono(mono, 4, 1) == 0);
    submit_current(input, 4);
    assert(!audio_capture_set_muted(true));
    assert(audio_capture_read_mono(mono, 4, 1) == 0);
    for (size_t i = 0; i < 4; ++i) assert(mono[i] == 0);
    assert(audio_capture_set_muted(false));
    assert(!audio_capture_is_muted());
    submit_current(input + 1, 1);
    assert(!audio_capture_set_muted(false));
    assert(audio_capture_read_mono(mono, 1, 1) == 1);
    assert(mono[0] == 1000);

    submit_current(input + 1, 1);
    audio_capture_reset_muted();
    assert(audio_capture_is_muted());
    submit_current(input + 1, 1);
    assert(audio_capture_set_muted(false));
    assert(audio_capture_read_mono(mono, 1, 1) == 0);
    assert(mono[0] == 0);
    audio_capture_frame_t incoming[AUDIO_CAPTURE_CAPACITY + 1];
    int16_t outgoing[2 * AUDIO_CAPTURE_CAPACITY];
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY + 1; ++i) {
        incoming[i] = (audio_capture_frame_t) {{(int16_t) i, -(int16_t) i}};
    }

    assert(audio_capture_stats().read_failures == 0);
    submit_current(incoming, AUDIO_CAPTURE_CAPACITY + 1);
    assert(audio_capture_read_stereo(outgoing, AUDIO_CAPTURE_CAPACITY, 1) == AUDIO_CAPTURE_CAPACITY);
    for (size_t i = 0; i < AUDIO_CAPTURE_CAPACITY; ++i) {
        assert(outgoing[2 * i] == incoming[i].pcm[0]);
        assert(outgoing[2 * i + 1] == incoming[i].pcm[1]);
    }
    const audio_capture_stats_t stats = audio_capture_stats();
    assert(stats.underrun_frames == 1);
    assert(stats.overrun_frames == 1);

    test_meter_windows();
    test_ring_wraparound();
    test_mono_partial_underrun();
    test_raw_volume_attenuates_before_clamp();
    test_in_flight_codec_reads();
    test_stereo_raw_slots();
    test_voice_mono_from_slot0();
    test_voice_output_burst();
    test_voice_mute_zeros();
    test_voice_failure_falls_back_to_raw();
    test_voice_runtime_fallback_reads_raw();
    test_voice_stall_falls_back_to_raw();
    test_voice_usb_reselect_drops_leftovers();
    test_voice_reset_waits_for_fresh_input();
    test_voice_mute_drops_leftovers();
    test_voice_usb_underrun_counts_zero_fill();
    test_voice_feed_does_not_count_usb_underrun();
    test_mic_volume_requests();
    test_voice_volume_applies_to_queued_samples();
    test_raw_volume_survives_stream_lifecycle();
    test_idle_capture_drops_codec_input();
    test_inactive_usb_pulls_return_silence();
}

// Host NS is an identity stub. Constant slot 0 = 300, slot 1 = 0:
// Raw would mix to 600; Voice keeps slot 0, 3-frame averages, upsamples, then 4× boosts to 1200.
static void test_voice_mono_from_slot0(void)
{
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 7000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 7000001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE);
    submit_current(input, 3);
    voice_test_step(7000002, NULL, NULL);
    assert(audio_capture_read_mono(mono, 3, 7000002) == 3);
    assert(mono[0] == 1200 && mono[1] == 1200 && mono[2] == 1200);

    // A second 3-frame window catches a 2-sample pending buffer overflow.
    const audio_capture_frame_t next[] = {{{150, 0}}, {{150, 0}}, {{150, 0}}};
    int16_t later[3];
    submit_current(next, 3);
    voice_test_step(7000003, NULL, NULL);
    assert(audio_capture_read_mono(later, 3, 7000003) == 3);
    assert(later[0] == 1200);
    assert(later[1] == 1000 && later[2] == 800);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_output_burst(void)
{
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    int16_t mono[3 * 1024];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 7500000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 7500001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    // The host stub produces one 16 kHz sample per step. Queue a full AFE
    // chunk before USB polls, including all three upsampled frames per sample.
    for (int i = 0; i < 1024; ++i) {
        submit_current(input, 3);
        voice_test_step(7500002 + i, NULL, NULL);
    }
    assert(audio_capture_read_mono(mono, 3 * 1024, 7564002) == 3 * 1024);
    assert(mono[0] == 1200 && mono[3 * 1024 - 1] == 1200);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_mute_zeros(void)
{
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 8000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 8000001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    submit_current(input, 3);
    voice_test_step(8000002, NULL, NULL);
    assert(audio_capture_set_muted(true));
    assert(audio_capture_read_mono(mono, 3, 8000002) == 0);
    assert(mono[0] == 0 && mono[1] == 0 && mono[2] == 0);
    assert(audio_capture_set_muted(false));
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_failure_falls_back_to_raw(void)
{
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 9000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9000001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_volume(-20 * 256));
    voice_test_fail_start(true);
    assert(!audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_RAW);
    submit_current(input, 3);
    assert(audio_capture_read_mono(mono, 3, 9000002) == 3);
    // Raw mix of slot 0=300 and slot 1=0, then 4× boost and −20 dB attenuation.
    assert(mono[0] == 60 && mono[1] == 60 && mono[2] == 60);
    voice_test_fail_start(false);
    assert(audio_capture_set_volume(0));
}

static void test_voice_runtime_fallback_reads_raw(void)
{
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 9100000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9100001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_volume(-20 * 256));
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE);
    submit_current(input, 3);
    voice_test_fail_runtime();
    voice_test_step(9100002, NULL, NULL);
    audio_capture_maintain(9100002);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_RAW);
    submit_current(input, 3);
    assert(audio_capture_read_mono(mono, 3, 9100002) == 3);
    assert(mono[0] == 60 && mono[1] == 60 && mono[2] == 60);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
    assert(audio_capture_set_volume(0));
}

static void test_voice_stall_falls_back_to_raw(void)
{
    const audio_capture_frame_t input[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    int16_t mono[3];
    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 14000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 14000001);
    audio_capture_set_muted(true);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    assert(audio_capture_read_mono(mono, 3, 14000002) == 0);
    audio_capture_maintain(14000002);
    assert(audio_capture_read_mono(mono, 3, 15000000) == 0);
    audio_capture_maintain(15000000);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE);

    audio_capture_set_muted(false);
    assert(audio_capture_read_mono(mono, 3, 15000001) == 0);
    audio_capture_maintain(15000001);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE);
    assert(audio_capture_read_mono(mono, 3, 15500001) == 0);
    audio_capture_maintain(15500001);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE);
    audio_capture_maintain(15500002);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_RAW);

    submit_current(input, 3);
    assert(audio_capture_read_mono(mono, 3, 15500003) == 3);
    assert(mono[0] == 600 && mono[1] == 600 && mono[2] == 600);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void reselect_voice_stream(void)
{
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_DESELECTED, 9200003);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9200004);
}

static void test_voice_usb_reselect_drops_leftovers(void)
{
    const audio_capture_frame_t first[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    const audio_capture_frame_t next[] = {{{30, 0}}, {{30, 0}}, {{30, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 9200000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9200001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    submit_current(first, 3);
    // The worker has read the old block but has yet to put it into the engine.
    voice_test_step(9200002, reselect_voice_stream, NULL);
    assert(audio_capture_read_mono(mono, 3, 9200005) == 0);
    submit_current(next, 3);
    voice_test_step(9200006, NULL, NULL);
    assert(audio_capture_read_mono(mono, 3, 9200006) == 3);
    assert(mono[0] == 120 && mono[1] == 120 && mono[2] == 120);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_reset_waits_for_fresh_input(void)
{
    const audio_capture_frame_t input[] = {{{300, 300}}, {{300, 300}}, {{300, 300}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 9250000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9250001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    voice_test_fail_reset();
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_DESELECTED, 9250002);
    voice_test_step(9250003, NULL, NULL);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_VOICE);

    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9250004);
    submit_current(input, 3);
    voice_test_step(9250005, NULL, NULL);
    assert(audio_capture_mode() == AUDIO_CAPTURE_MODE_RAW);
    submit_current(input, 3);
    assert(audio_capture_read_mono(mono, 3, 9250006) == 3);
    assert(mono[0] == 1200 && mono[1] == 1200 && mono[2] == 1200);
    audio_capture_maintain(9250007);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_mute_drops_leftovers(void)
{
    const audio_capture_frame_t first[] = {{{300, 0}}, {{300, 0}}, {{300, 0}}};
    const audio_capture_frame_t next[] = {{{30, 0}}, {{30, 0}}, {{30, 0}}};
    int16_t mono[3];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 9300000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9300001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    submit_current(first, 3);
    // The engine has returned audio, but it belongs to the pre-Mute capture.
    voice_test_step(9300002, NULL, toggle_mute);
    assert(audio_capture_read_mono(mono, 3, 9300003) == 0);
    submit_current(first, 1);
    voice_test_step(9300004, NULL, NULL);
    toggle_mute();
    submit_current(next, 3);
    voice_test_step(9300005, NULL, NULL);
    assert(audio_capture_read_mono(mono, 3, 9300005) == 3);
    assert(mono[0] == 120 && mono[1] == 120 && mono[2] == 120);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_usb_underrun_counts_zero_fill(void)
{
    int16_t mono[3];
    const unsigned underruns = audio_capture_stats().underrun_frames;

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 9400000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 9400001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    assert(audio_capture_read_mono(mono, 3, 9400002) == 0);
    assert(mono[0] == 0 && mono[1] == 0 && mono[2] == 0);
    assert(audio_capture_stats().underrun_frames == underruns + 3);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_voice_feed_does_not_count_usb_underrun(void)
{
    const unsigned underruns = audio_capture_stats().underrun_frames;

    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_VOICE));
    voice_test_step(9400003, NULL, NULL);
    assert(audio_capture_stats().underrun_frames == underruns);
    assert(audio_capture_set_mode(AUDIO_CAPTURE_MODE_RAW));
}

static void test_stereo_raw_slots(void)
{
    const audio_capture_frame_t input[] = {{{-32768, 32767}}, {{1000, -500}}, {{9, 15}}};
    int16_t stereo[8];

    audio_capture_usb_transition(MICROPHONE_STREAM_MOUNTED, 6000000);
    audio_capture_usb_transition(MICROPHONE_STREAM_INTERFACE_SELECTED, 6000001);
    audio_capture_set_muted(false);
    assert(audio_capture_set_volume(-20 * 256));
    submit_current(input, 3);
    assert(audio_capture_read_stereo(stereo, 4, 6000002) == 3);
    assert(stereo[0] == -32768 && stereo[1] == 32767);
    assert(stereo[2] == 1000 && stereo[3] == -500);
    assert(stereo[4] == 9 && stereo[5] == 15);
    assert(stereo[6] == 0 && stereo[7] == 0);

    submit_current(input + 1, 1);
    assert(audio_capture_set_muted(true));
    assert(audio_capture_read_stereo(stereo, 2, 6000003) == 0);
    assert(stereo[0] == 0 && stereo[1] == 0 && stereo[2] == 0 && stereo[3] == 0);
    assert(audio_capture_set_muted(false));
    assert(audio_capture_set_volume(0));
}
