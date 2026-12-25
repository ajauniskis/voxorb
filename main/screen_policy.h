#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "audio_capture.h"

typedef enum {
    SCREEN_BLANK,
    SCREEN_MICROPHONE,
    SCREEN_SETTINGS,
    SCREEN_NO_HOST,
} screen_t;

typedef struct {
    bool settings_open;
    bool touch_was_down;
    bool host_was_ready;
    bool was_streaming;
    bool idle_blanked;
    bool dimmed;
    bool consume_wake_tap;
    int64_t settings_activity_us;
    int64_t idle_activity_us;
    int64_t no_host_until_us;
    int64_t meter_due_us;
    unsigned peak_generation;
    unsigned displayed_window;
} screen_policy_t;

typedef struct {
    screen_t screen;
    bool streaming;
    bool dimmed;
    bool consume_wake_tap;
    bool clear_meter;
    bool show_meter;
    unsigned peak;
} screen_view_t;

// Start with a zero-initialized policy. Times use the monotonic device clock.
void screen_policy_power(screen_policy_t *policy, int64_t now_us, bool host_ready);
void screen_policy_tap(screen_policy_t *policy, int64_t now_us, bool host_ready);
// Activity age includes input observed by the display. A held touch and its release
// also count as activity. Call after processing any PWR event.
screen_view_t screen_policy_refresh(screen_policy_t *policy, int64_t now_us, bool host_ready,
                                    bool touch_down, uint32_t activity_age_ms,
                                    audio_capture_meter_t meter);
