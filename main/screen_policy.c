#include "screen_policy.h"

enum {
    NO_HOST_DURATION_US = 3000000,
    SETTINGS_IDLE_TIMEOUT_US = 10000000,
    STREAM_DIM_TIMEOUT_US = 30000000,
    IDLE_BLANK_TIMEOUT_US = 60000000,
    METER_WINDOW_US = 100000,
};

boot_result_t boot_screen_step(boot_screen_t *boot, int64_t now_us, boot_result_t result)
{
    const int64_t elapsed = now_us - boot->started_us;
    if (boot->result == BOOT_PENDING && elapsed >= 1000000) {
        if (result != BOOT_PENDING || elapsed >= 10000000) {
            boot->result = result == BOOT_PENDING ? BOOT_TIMEOUT : result;
            boot->exit_us = now_us;
        }
    }
    return boot->exit_us && now_us - boot->exit_us >= BOOT_EXIT_US ? boot->result : BOOT_PENDING;
}

void screen_policy_boot_complete(screen_policy_t *policy, int64_t now_us)
{
    // The first refresh cancels this immediately if USB is already awake.
    policy->no_host_until_us = now_us + NO_HOST_DURATION_US;
}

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

bool screen_policy_power(screen_policy_t *policy, int64_t now_us, bool host_ready)
{
    toggle_settings(policy, now_us, host_ready);
    return policy->settings_open;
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
    // LVGL can refresh on SHORT_CLICKED before dispatching CLICKED for the same tap.
    policy->wake_tap_pending = policy->consume_wake_tap;
}

bool screen_policy_can_mute(const screen_policy_t *policy)
{
    return policy->shown_screen == SCREEN_MICROPHONE && !policy->consume_wake_tap;
}

screen_panel_action_t screen_policy_first_frame(screen_policy_t *policy)
{
    if (policy->first_frame_ready) {
        return SCREEN_PANEL_UNCHANGED;
    }
    policy->first_frame_ready = true;
    return policy->panel_level;
}

screen_view_t screen_policy_refresh(screen_policy_t *policy, screen_observation_t observation)
{
    const int64_t now_us = observation.now_us;
    const bool host_ready = observation.host_ready;
    const bool touch_down = observation.touch_down;
    const audio_capture_meter_t meter = observation.meter;
    const bool streaming = host_ready && meter.streaming;
    const int64_t observed_activity_us = now_us - (int64_t)observation.activity_age_ms * 1000;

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
            if (!touch_down && !wake_tap_released && !policy->wake_tap_pending) {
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
    policy->wake_tap_pending = false;

    screen_view_t view = {
        .screen = policy->settings_open ? SCREEN_SETTINGS :
                  host_ready ? (policy->idle_blanked ? SCREEN_BLANK : SCREEN_MICROPHONE) :
                  now_us < policy->no_host_until_us ? SCREEN_NO_HOST : SCREEN_BLANK,
        .streaming = streaming,
        .panel_action = SCREEN_PANEL_UNCHANGED,
    };
    view.dimmed = policy->dimmed && view.screen == SCREEN_MICROPHONE;
    view.refresh_battery = policy->shown_screen == SCREEN_BLANK && view.screen != SCREEN_BLANK;
    const screen_panel_action_t level = view.screen == SCREEN_BLANK ? SCREEN_PANEL_BLANK :
                                        view.dimmed ? SCREEN_PANEL_DIMMED : SCREEN_PANEL_SELECTED;
    if (policy->first_frame_ready &&
        (level != policy->panel_level ||
         (level != SCREEN_PANEL_BLANK && observation.brightness != policy->brightness))) {
        view.panel_action = level;
    }
    policy->shown_screen = view.screen;
    policy->panel_level = level;
    policy->brightness = observation.brightness;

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
