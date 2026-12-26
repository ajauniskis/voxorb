#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "battery.h"

enum {
    BATTERY_ABSENT_ICON_US = 10000000,
};

// Tracks a 10-second no-battery show. Wake does not restart it.
typedef struct {
    bool absent;
    bool hidden;
    bool ticking;
    int64_t shown_us;
    int64_t last_us;
} battery_absent_icon_t;

typedef struct {
    bool show_case;
    bool show_slash;
    bool show_bolt;
    bool has_percent;
    bool absent;
} battery_gauge_view_t;

// Start with a zero-initialized icon. `visible` is true only while the
// microphone screen is showing.
battery_gauge_view_t battery_gauge_refresh(battery_absent_icon_t *icon, battery_status_t status,
                                           int64_t now_us, bool visible);
