#include "screen_policy.h"

enum {
    NO_HOST_DURATION_US = 3000000,
    SETTINGS_IDLE_TIMEOUT_US = 10000000,
    STREAM_DIM_TIMEOUT_US = 30000000,
    IDLE_BLANK_TIMEOUT_US = 60000000,
    METER_WINDOW_US = 100000,
};

static void note_activity(screen_policy_t *policy, int64_t now_us)
{
    policy->idle_activity_us = now_us;
}

static void restore_selected_brightness(screen_policy_t *policy)
{
    policy->dimmed = false;
}

static void wake_from_idle(screen_policy_t *policy, int64_t now_us)
{
    policy->idle_blanked = false;
    policy->consume_wake_tap = true;
    restore_selected_brightness(policy);
    note_activity(policy, now_us);
}

static void restore_visible_brightness(screen_policy_t *policy, int64_t now_us)
{
    restore_selected_brightness(policy);
    note_activity(policy, now_us);
}

static void toggle_settings(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    policy->settings_open = !policy->settings_open;
    if (policy->settings_open) {
        policy->touch_was_down = false;
        policy->settings_activity_us = now_us;
        policy->idle_blanked = false;
        policy->consume_wake_tap = false;
        restore_selected_brightness(policy);
        note_activity(policy, now_us);
    } else {
        restore_selected_brightness(policy);
        note_activity(policy, now_us);
        if (!host_ready) {
            policy->no_host_until_us = now_us + NO_HOST_DURATION_US;
        }
    }
}

void screen_policy_power(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    toggle_settings(policy, now_us, host_ready);
}

void screen_policy_tap(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    if (policy->settings_open) {
        return;
    }
    if (!host_ready) {
        policy->no_host_until_us = now_us + NO_HOST_DURATION_US;
        return;
    }
    if (policy->idle_blanked) {
        wake_from_idle(policy, now_us);
    } else if (policy->dimmed) {
        // The microphone screen is still visible, so this tap may also mute.
        restore_visible_brightness(policy, now_us);
    }
}

screen_view_t screen_policy_refresh(screen_policy_t *policy, int64_t now_us, bool host_ready,
                                    bool touch_down, uint32_t activity_age_ms,
                                    audio_capture_meter_t meter)
{
    const bool streaming = host_ready && meter.streaming;
    const int64_t observed_activity_us = now_us - (int64_t)activity_age_ms * 1000;

    if (policy->settings_open) {
        // The display also observes short taps that can fall between refreshes.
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

    if (host_ready && !policy->host_was_ready) {
        policy->idle_blanked = false;
        policy->consume_wake_tap = false;
        restore_selected_brightness(policy);
        note_activity(policy, now_us);
    }
    policy->host_was_ready = host_ready;

    if (streaming && !policy->was_streaming) {
        policy->idle_blanked = false;
        policy->consume_wake_tap = false;
        restore_selected_brightness(policy);
        note_activity(policy, now_us);
    } else if (!streaming && policy->was_streaming) {
        // Keep the current brightness for the idle window after a stream ends.
        policy->idle_blanked = false;
        note_activity(policy, now_us);
    }
    policy->was_streaming = streaming;

    if (!host_ready) {
        policy->idle_blanked = false;
        policy->consume_wake_tap = false;
        restore_selected_brightness(policy);
    } else {
        policy->no_host_until_us = 0;
    }

    if (host_ready && !policy->settings_open) {
        const bool touch_activity = touch_down || policy->touch_was_down;
        if (streaming) {
            if (touch_activity) {
                restore_visible_brightness(policy, now_us);
            } else if (observed_activity_us > policy->idle_activity_us) {
                restore_visible_brightness(policy, observed_activity_us);
            }
            policy->touch_was_down = touch_down;
            if (!policy->dimmed &&
                now_us - policy->idle_activity_us >= STREAM_DIM_TIMEOUT_US) {
                policy->dimmed = true;
            }
        } else {
            if (policy->idle_blanked &&
                (touch_activity || observed_activity_us > policy->idle_activity_us)) {
                wake_from_idle(policy, now_us);
            } else if (!policy->idle_blanked) {
                if (touch_activity) {
                    restore_visible_brightness(policy, now_us);
                } else if (observed_activity_us > policy->idle_activity_us) {
                    restore_visible_brightness(policy, observed_activity_us);
                }
            }
            const bool wake_tap_released = policy->touch_was_down && !touch_down;
            if (!policy->settings_open) {
                policy->touch_was_down = touch_down;
            }
            // Keep the wake tap consumed through release so the click cannot mute.
            if (policy->consume_wake_tap && !touch_down && !wake_tap_released) {
                policy->consume_wake_tap = false;
            }
            if (!policy->idle_blanked &&
                now_us - policy->idle_activity_us >= IDLE_BLANK_TIMEOUT_US) {
                policy->idle_blanked = true;
                restore_selected_brightness(policy);
            }
        }
    } else if (!policy->settings_open) {
        policy->touch_was_down = touch_down;
    }

    screen_view_t view = {
        .screen = policy->settings_open ? SCREEN_SETTINGS :
                  host_ready ? (policy->idle_blanked ? SCREEN_BLANK : SCREEN_MICROPHONE) :
                  now_us < policy->no_host_until_us ? SCREEN_NO_HOST : SCREEN_BLANK,
        .streaming = streaming,
        .consume_wake_tap = policy->consume_wake_tap,
    };
    view.dimmed = policy->dimmed && view.screen == SCREEN_MICROPHONE;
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
