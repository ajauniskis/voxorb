#include "screen_policy.h"

enum {
    NO_HOST_DURATION_US = 3000000,
    SETTINGS_IDLE_TIMEOUT_US = 10000000,
    METER_WINDOW_US = 100000,
};

static void toggle_settings(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    policy->settings_open = !policy->settings_open;
    if (policy->settings_open) {
        policy->touch_was_down = false;
        policy->settings_activity_us = now_us;
    } else if (!host_ready) {
        policy->no_host_until_us = now_us + NO_HOST_DURATION_US;
    }
}

void screen_policy_power(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    toggle_settings(policy, now_us, host_ready);
}

void screen_policy_tap(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    if (!policy->settings_open && !host_ready) {
        policy->no_host_until_us = now_us + NO_HOST_DURATION_US;
    }
}

screen_view_t screen_policy_refresh(screen_policy_t *policy, int64_t now_us, bool host_ready,
                                    bool touch_down, uint32_t activity_age_ms,
                                    audio_capture_meter_t meter)
{
    if (policy->settings_open) {
        // The display also observes short taps that can fall between refreshes.
        const int64_t observed_activity_us = now_us - (int64_t)activity_age_ms * 1000;
        if (touch_down || policy->touch_was_down) {
            policy->settings_activity_us = now_us;
        } else if (observed_activity_us > policy->settings_activity_us) {
            policy->settings_activity_us = observed_activity_us;
        }
        policy->touch_was_down = touch_down;
        if (now_us - policy->settings_activity_us >= SETTINGS_IDLE_TIMEOUT_US) {
            toggle_settings(policy, now_us, host_ready);
        }
    }

    if (host_ready) {
        policy->no_host_until_us = 0;
    }
    screen_view_t view = {
        .screen = policy->settings_open ? SCREEN_SETTINGS :
                  host_ready ? SCREEN_MICROPHONE :
                  now_us < policy->no_host_until_us ? SCREEN_NO_HOST : SCREEN_BLANK,
        .streaming = host_ready && meter.streaming,
    };
    const bool meter_enabled = view.streaming && !meter.muted;
    if (!meter_enabled || meter.peak_generation != policy->peak_generation) {
        view.clear_meter = true;
        policy->peak_generation = meter.peak_generation;
        policy->displayed_window = 0;
    }
    if (meter_enabled && now_us >= policy->meter_due_us &&
        meter.completed_windows != policy->displayed_window) {
        view.show_meter = true;
        view.peak = meter.peak;
        policy->displayed_window = meter.completed_windows;
        policy->meter_due_us = now_us + METER_WINDOW_US;
    }
    return view;
}
