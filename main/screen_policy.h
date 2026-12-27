#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "audio_capture.h"

typedef enum {
    BOOT_PENDING,
    BOOT_READY,
    BOOT_USB_ERROR,
    BOOT_MIC_ERROR,
    BOOT_TIMEOUT,
} boot_result_t;

typedef struct {
    int64_t started_us;
    int64_t exit_us;
    boot_result_t result;
} boot_screen_t;

enum { BOOT_BARS_OUT_US = 160000, BOOT_EXIT_US = BOOT_BARS_OUT_US + 80000 };

// Called only after the first visible frame. Pending includes the exit animation.
boot_result_t boot_screen_step(boot_screen_t *boot, int64_t now_us, boot_result_t result);

typedef enum {
    SCREEN_BLANK,
    SCREEN_MICROPHONE,
    SCREEN_SETTINGS,
    SCREEN_NO_HOST,
} screen_t;

typedef enum {
    SCREEN_PANEL_BLANK,
    SCREEN_PANEL_SELECTED,
    SCREEN_PANEL_DIMMED,
    SCREEN_PANEL_UNCHANGED,
} screen_panel_action_t;

typedef struct {
    bool settings_open;
    bool touch_was_down;
    bool host_was_ready;
    bool was_streaming;
    bool idle_blanked;
    bool dimmed;
    bool consume_wake_tap;
    bool wake_tap_pending;
    bool first_frame_ready;
    screen_t shown_screen;
    screen_panel_action_t panel_level;
    uint8_t brightness;
    int64_t settings_activity_us;
    int64_t idle_activity_us;
    int64_t no_host_until_us;
    int64_t meter_due_us;
    unsigned peak_generation;
    unsigned displayed_window;
} screen_policy_t;

typedef struct {
    int64_t now_us;
    bool host_ready;
    bool touch_down;
    uint32_t activity_age_ms;
    uint8_t brightness;
    audio_capture_meter_t meter;
} screen_observation_t;

typedef struct {
    screen_t screen;
    bool streaming;
    bool dimmed;
    screen_panel_action_t panel_action;
    bool refresh_battery;
    bool clear_meter;
    bool show_meter;
    unsigned peak;
} screen_view_t;

// Start with a zero-initialized policy. Times use the monotonic device clock.
// Start the initial disconnected window at the handoff to the normal UI.
void screen_policy_boot_complete(screen_policy_t *policy, int64_t now_us);
// Returns true when opening Settings should restart the display's activity clock.
bool screen_policy_power(screen_policy_t *policy, int64_t now_us, bool host_ready);
void screen_policy_tap(screen_policy_t *policy, int64_t now_us, bool host_ready);
bool screen_policy_can_mute(const screen_policy_t *policy);
// Call after the display has rendered its first frame.
screen_panel_action_t screen_policy_first_frame(screen_policy_t *policy);
// Activity age includes input observed by the display. A held touch and its release
// also count as activity. Call after processing any PWR event.
screen_view_t screen_policy_refresh(screen_policy_t *policy, screen_observation_t observation);
