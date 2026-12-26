#include "battery_gauge.h"

battery_gauge_view_t battery_gauge_refresh(battery_absent_icon_t *icon, battery_status_t status,
                                           int64_t now_us, bool visible, bool wake)
{
    const bool absent = battery_status_absent(status);
    const bool charging = battery_status_charging(status);

    if (!absent) {
        *icon = (battery_absent_icon_t){0};
    } else {
        if (!icon->absent || wake) {
            icon->hidden = false;
            icon->shown_us = 0;
            icon->ticking = false;
        }
        icon->absent = true;

        if (visible && !icon->hidden) {
            if (icon->ticking) {
                icon->shown_us += now_us - icon->last_us;
            }
            icon->last_us = now_us;
            icon->ticking = true;
            if (icon->shown_us >= BATTERY_ABSENT_ICON_US) {
                icon->hidden = true;
                icon->ticking = false;
            }
        } else {
            icon->ticking = false;
        }
    }

    const bool show_slash = absent && !icon->hidden;
    return (battery_gauge_view_t){
        .show_slash = show_slash,
        // A present battery keeps the bolt. With no battery the bolt hides with the slash.
        .show_bolt = charging && (!absent || show_slash),
        .has_percent = battery_status_has_percent(status),
        .absent = absent,
    };
}
