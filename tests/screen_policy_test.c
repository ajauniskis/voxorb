#include <assert.h>
#include <stdint.h>

#include "screen_policy.h"

static screen_view_t refresh(screen_policy_t *policy, int64_t now, bool host, bool touch,
                             uint32_t idle_ms, audio_capture_meter_t meter)
{
    return screen_policy_refresh(policy, now, host, touch, idle_ms, meter);
}

static void test_idle_blanking(void)
{
    screen_policy_t policy = {0};
    audio_capture_meter_t meter = {0};
    const uint32_t no_activity = UINT32_MAX;
    const int64_t ready_us = 1000000;
    const int64_t blank_us = ready_us + 60000000;

    assert(refresh(&policy, ready_us, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, blank_us - 1, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, blank_us, true, false, no_activity, meter).screen == SCREEN_BLANK);

    // The first complete tap only wakes. Mute stays a later tap.
    screen_view_t view = refresh(&policy, blank_us + 1000, true, true, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.consume_wake_tap);
    view = refresh(&policy, blank_us + 2000, true, false, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.consume_wake_tap);
    view = refresh(&policy, blank_us + 2020, true, false, 20, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.consume_wake_tap);

    // Idle counts from the end of a touch.
    assert(refresh(&policy, blank_us + 3000, true, true, 0, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, blank_us + 13000, true, false, 0, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, blank_us + 13000 + 59999999, true, false, no_activity, meter).screen ==
           SCREEN_MICROPHONE);
    assert(refresh(&policy, blank_us + 13000 + 60000000, true, false, no_activity, meter).screen ==
           SCREEN_BLANK);

    // A tap observed between refreshes also wakes and is consumed.
    screen_policy_tap(&policy, blank_us + 80000000, true);
    view = refresh(&policy, blank_us + 80000000, true, false, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.consume_wake_tap);
}

static void test_idle_window_restarts(void)
{
    screen_policy_t policy = {0};
    audio_capture_meter_t meter = {0};
    const uint32_t no_activity = UINT32_MAX;

    assert(refresh(&policy, 0, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    meter.streaming = true;
    assert(refresh(&policy, 50000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    meter.streaming = false;
    assert(refresh(&policy, 51000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 110999999, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 111000000, true, false, no_activity, meter).screen == SCREEN_BLANK);

    // Starting a stream wakes the screen, including while muted.
    meter.streaming = true;
    meter.muted = true;
    assert(refresh(&policy, 111000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    meter.streaming = false;
    meter.muted = false;
    assert(refresh(&policy, 112000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);

    screen_policy_power(&policy, 113000000, true);
    assert(refresh(&policy, 113000000, true, false, no_activity, meter).screen == SCREEN_SETTINGS);
    screen_policy_power(&policy, 114000000, true);
    assert(refresh(&policy, 114000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 173999999, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 174000000, true, false, no_activity, meter).screen == SCREEN_BLANK);

    // Host readiness starts a fresh idle window.
    assert(refresh(&policy, 175000000, false, false, no_activity, meter).screen == SCREEN_BLANK);
    assert(refresh(&policy, 176000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 235999999, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 236000000, true, false, no_activity, meter).screen == SCREEN_BLANK);

    // PWR opens Settings directly from the idle blank.
    screen_policy_power(&policy, 237000000, true);
    assert(refresh(&policy, 237000000, true, false, no_activity, meter).screen == SCREEN_SETTINGS);
}

static void test_streaming_does_not_blank(void)
{
    screen_policy_t policy = {0};
    audio_capture_meter_t meter = { .streaming = true };
    const uint32_t no_activity = UINT32_MAX;

    assert(refresh(&policy, 0, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 120000000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
}

int main(void)
{
    screen_policy_t policy = {0};
    audio_capture_meter_t meter = {0};
    const uint32_t no_activity = UINT32_MAX;

    assert(refresh(&policy, 0, false, false, no_activity, meter).screen == SCREEN_BLANK);
    screen_policy_tap(&policy, 1000000, false);
    assert(refresh(&policy, 3999999, false, false, no_activity, meter).screen == SCREEN_NO_HOST);
    assert(refresh(&policy, 4000000, false, false, no_activity, meter).screen == SCREEN_BLANK);

    screen_policy_tap(&policy, 5000000, false);
    assert(refresh(&policy, 5100000, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 5200000, false, false, no_activity, meter).screen == SCREEN_BLANK);

    // Settings survives host changes, and a held touch and its release extend the timeout.
    screen_policy_power(&policy, 6000000, false);
    assert(refresh(&policy, 17000000, true, true, no_activity, meter).screen == SCREEN_SETTINGS);
    assert(refresh(&policy, 26000000, false, true, no_activity, meter).screen == SCREEN_SETTINGS);
    assert(refresh(&policy, 27000000, false, false, no_activity, meter).screen == SCREEN_SETTINGS);
    assert(refresh(&policy, 36999999, false, false, no_activity, meter).screen == SCREEN_SETTINGS);
    assert(refresh(&policy, 37000000, false, false, no_activity, meter).screen == SCREEN_NO_HOST);
    assert(refresh(&policy, 40000000, false, false, no_activity, meter).screen == SCREEN_BLANK);

    // A display-observed tap between refreshes also extends the timeout.
    screen_policy_power(&policy, 41000000, true);
    assert(refresh(&policy, 50000000, true, false, 1000, meter).screen == SCREEN_SETTINGS);
    assert(refresh(&policy, 59000000, true, false, 9999, meter).screen == SCREEN_SETTINGS);
    // PWR wins even if a touch is held.
    screen_policy_power(&policy, 60000000, true);
    assert(refresh(&policy, 60000000, true, true, 0, meter).screen == SCREEN_MICROPHONE);

    meter.streaming = true;
    meter.peak_generation = 1;
    meter.completed_windows = 1;
    meter.peak = 1200;
    screen_view_t view = refresh(&policy, 61000000, true, false, no_activity, meter);
    assert(view.clear_meter && view.show_meter && view.peak == 1200);
    meter.completed_windows = 2;
    view = refresh(&policy, 61099999, true, false, no_activity, meter);
    assert(!view.clear_meter && !view.show_meter);
    view = refresh(&policy, 61100000, true, false, no_activity, meter);
    assert(view.show_meter);
    meter.muted = true;
    view = refresh(&policy, 61100001, true, false, no_activity, meter);
    assert(view.clear_meter && !view.show_meter);
    meter.muted = false;
    meter.peak_generation++;
    meter.completed_windows = 0;
    view = refresh(&policy, 61200000, true, false, no_activity, meter);
    assert(view.clear_meter && !view.show_meter);
    view = refresh(&policy, 61300000, false, false, no_activity, meter);
    assert(view.clear_meter && !view.streaming);

    test_idle_blanking();
    test_idle_window_restarts();
    test_streaming_does_not_blank();
    return 0;
}
