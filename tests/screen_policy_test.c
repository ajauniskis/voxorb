#include <assert.h>
#include <stdint.h>

#include "screen_policy.h"

static screen_view_t refresh(screen_policy_t *policy, int64_t now, bool host, bool touch,
                             uint32_t idle_ms, audio_capture_meter_t meter)
{
    return screen_policy_refresh(policy, (screen_observation_t){
        .now_us = now,
        .host_ready = host,
        .touch_down = touch,
        .activity_age_ms = idle_ms,
        .meter = meter,
    });
}

static void test_boot_handoff(void)
{
    boot_screen_t boot = {.started_us = 500000};
    assert(boot_screen_step(&boot, 1499999, BOOT_READY) == BOOT_PENDING);
    assert(!boot.exit_us);
    assert(boot_screen_step(&boot, 1500000, BOOT_READY) == BOOT_PENDING);
    assert(boot_screen_step(&boot, 1739999, BOOT_READY) == BOOT_PENDING);
    assert(boot_screen_step(&boot, 1740000, BOOT_READY) == BOOT_READY);

    // A long boot and the entire exit animation precede the three-second window.
    boot = (boot_screen_t){0};
    assert(boot_screen_step(&boot, 6000000, BOOT_PENDING) == BOOT_PENDING);
    assert(boot_screen_step(&boot, 7000000, BOOT_READY) == BOOT_PENDING);
    const int64_t done = 7000000 + BOOT_EXIT_US;
    assert(boot_screen_step(&boot, done, BOOT_READY) == BOOT_READY);
    screen_policy_t policy = {0};
    screen_policy_boot_complete(&policy, done);
    audio_capture_meter_t meter = {0};
    assert(refresh(&policy, done, false, false, 0, meter).screen == SCREEN_NO_HOST);
    assert(refresh(&policy, done + 2999999, false, false, 0, meter).screen == SCREEN_NO_HOST);
    assert(refresh(&policy, done + 3000000, false, false, 0, meter).screen == SCREEN_BLANK);

    // A host arriving during the message cancels the rest of the window.
    policy = (screen_policy_t){0};
    screen_policy_boot_complete(&policy, done);
    assert(refresh(&policy, done, false, false, 0, meter).screen == SCREEN_NO_HOST);
    assert(refresh(&policy, done + 1, true, false, 0, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, done + 2, false, false, 0, meter).screen == SCREEN_BLANK);
}

static void test_boot_failure(void)
{
    boot_screen_t boot = {0};
    assert(boot_screen_step(&boot, 9999999, BOOT_PENDING) == BOOT_PENDING);
    assert(!boot.exit_us);
    assert(boot_screen_step(&boot, 10000000, BOOT_PENDING) == BOOT_PENDING);
    assert(boot_screen_step(&boot, 10000000 + BOOT_EXIT_US, BOOT_READY) == BOOT_TIMEOUT);
    for (boot_result_t error = BOOT_USB_ERROR; error <= BOOT_MIC_ERROR; ++error) {
        boot = (boot_screen_t){0};
        assert(boot_screen_step(&boot, 1000000, error) == BOOT_PENDING);
        assert(boot_screen_step(&boot, 1000000 + BOOT_EXIT_US, error) == error);
    }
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
    assert(view.screen == SCREEN_MICROPHONE && !screen_policy_can_mute(&policy));
    view = refresh(&policy, blank_us + 2000, true, false, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && !screen_policy_can_mute(&policy));
    // LVGL dispatches SHORT_CLICKED before CLICKED for the same tap.
    screen_policy_tap(&policy, blank_us + 2000, true);
    view = refresh(&policy, blank_us + 2000, true, false, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && !screen_policy_can_mute(&policy));
    view = refresh(&policy, blank_us + 2020, true, false, 20, meter);
    assert(view.screen == SCREEN_MICROPHONE && screen_policy_can_mute(&policy));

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
    assert(view.screen == SCREEN_MICROPHONE && !screen_policy_can_mute(&policy));
    refresh(&policy, blank_us + 80020000, true, false, 20, meter);
    assert(screen_policy_can_mute(&policy));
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

static void test_streaming_dims_without_blanking(void)
{
    screen_policy_t policy = {0};
    audio_capture_meter_t meter = { .streaming = true };
    const uint32_t no_activity = UINT32_MAX;

    screen_view_t view = refresh(&policy, 0, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed);
    view = refresh(&policy, 29999999, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed);
    view = refresh(&policy, 30000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.dimmed && screen_policy_can_mute(&policy));
    view = refresh(&policy, 120000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.dimmed);

    // Mute does not blank or undim a stream.
    meter.muted = true;
    view = refresh(&policy, 121000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.dimmed && view.streaming);

    // Touch restores brightness. The visible mic tap is not consumed.
    view = refresh(&policy, 122000000, true, true, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed && screen_policy_can_mute(&policy));
    view = refresh(&policy, 122001000, true, false, 0, meter);
    assert(!view.dimmed && screen_policy_can_mute(&policy));
    view = refresh(&policy, 122001000 + 29999999, true, false, no_activity, meter);
    assert(!view.dimmed);
    view = refresh(&policy, 122001000 + 30000000, true, false, no_activity, meter);
    assert(view.dimmed);

    // A tap observed between refreshes also restores brightness.
    screen_policy_tap(&policy, 160000000, true);
    view = refresh(&policy, 160000000, true, false, 0, meter);
    assert(!view.dimmed && screen_policy_can_mute(&policy));
}

static void test_stream_end_keeps_brightness(void)
{
    screen_policy_t policy = {0};
    audio_capture_meter_t meter = { .streaming = true };
    const uint32_t no_activity = UINT32_MAX;

    assert(refresh(&policy, 0, true, false, no_activity, meter).screen == SCREEN_MICROPHONE);
    assert(refresh(&policy, 30000000, true, false, no_activity, meter).dimmed);

    meter.streaming = false;
    screen_view_t view = refresh(&policy, 31000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.dimmed && !view.streaming);
    view = refresh(&policy, 90999999, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && view.dimmed);
    view = refresh(&policy, 91000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_BLANK && !view.dimmed);

    // A new stream restores the selected brightness, including while muted.
    meter.streaming = true;
    meter.muted = true;
    view = refresh(&policy, 91000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed && view.streaming);

    meter.streaming = false;
    view = refresh(&policy, 92000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed);
    view = refresh(&policy, 152000000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_BLANK);

    // Touch after a dimmed stream ends restores brightness and restarts idle.
    meter.streaming = true;
    meter.muted = false;
    assert(!refresh(&policy, 153000000, true, false, no_activity, meter).dimmed);
    assert(refresh(&policy, 183000000, true, false, no_activity, meter).dimmed);
    meter.streaming = false;
    assert(refresh(&policy, 184000000, true, false, no_activity, meter).dimmed);
    view = refresh(&policy, 185000000, true, true, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed && screen_policy_can_mute(&policy));
    view = refresh(&policy, 185001000, true, false, 0, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed && screen_policy_can_mute(&policy));
    view = refresh(&policy, 245000999, true, false, no_activity, meter);
    assert(view.screen == SCREEN_MICROPHONE && !view.dimmed);
    view = refresh(&policy, 245001000, true, false, no_activity, meter);
    assert(view.screen == SCREEN_BLANK);
}

static void test_panel_and_battery_effects(void)
{
    screen_policy_t policy = {0};
    screen_observation_t observation = {
        .host_ready = true,
        .activity_age_ms = UINT32_MAX,
        .meter.streaming = true,
    };

    screen_view_t view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_UNCHANGED && view.refresh_battery);
    assert(screen_policy_first_frame(&policy) == SCREEN_PANEL_SELECTED);
    assert(screen_policy_first_frame(&policy) == SCREEN_PANEL_UNCHANGED);

    observation.now_us = 30000000;
    view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_DIMMED && !view.refresh_battery);
    observation.meter.streaming = false;
    view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_UNCHANGED && !view.refresh_battery);

    observation.now_us = 90000000;
    view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_BLANK && !view.refresh_battery);
    assert(!screen_policy_can_mute(&policy));
    view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_UNCHANGED && !view.refresh_battery);

    ++observation.now_us;
    observation.touch_down = true;
    view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_SELECTED && view.refresh_battery);
    assert(!screen_policy_can_mute(&policy));
    view = screen_policy_refresh(&policy, observation);
    assert(view.panel_action == SCREEN_PANEL_UNCHANGED && !view.refresh_battery);
}

static void test_first_frame_and_preset_change(void)
{
    screen_policy_t policy = {0};
    screen_observation_t observation = {0};
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_UNCHANGED);
    assert(screen_policy_first_frame(&policy) == SCREEN_PANEL_BLANK);
    observation.brightness = 1;
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_UNCHANGED);

    assert(screen_policy_power(&policy, 0, false));
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_SELECTED);
    observation.brightness = 2;
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_SELECTED);
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_UNCHANGED);
    assert(!screen_policy_power(&policy, 0, false));
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_UNCHANGED);

    // A preset change observed before the first frame must leave the panel dark.
    policy = (screen_policy_t){0};
    assert(screen_policy_power(&policy, 0, false));
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_UNCHANGED);
    observation.brightness = 1;
    assert(screen_policy_refresh(&policy, observation).panel_action == SCREEN_PANEL_UNCHANGED);
    assert(screen_policy_first_frame(&policy) == SCREEN_PANEL_SELECTED);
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

    test_boot_handoff();
    test_boot_failure();
    test_idle_blanking();
    test_idle_window_restarts();
    test_streaming_dims_without_blanking();
    test_stream_end_keeps_brightness();
    test_panel_and_battery_effects();
    test_first_frame_and_preset_change();
    return 0;
}
