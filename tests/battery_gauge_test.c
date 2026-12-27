#include <assert.h>

#include "battery.h"
#include "battery_gauge.h"

static battery_status_t sample(int8_t percent, int8_t present, int8_t charging)
{
    return (battery_status_t){
        .percent = percent,
        .present = present,
        .charging = charging,
        .vbus_good = 1,
    };
}

static battery_gauge_view_t refresh(battery_absent_icon_t *icon, battery_status_t status,
                                    int64_t now_us, bool visible)
{
    return battery_gauge_refresh(icon, status, now_us, visible);
}

static void test_mapping(void)
{
    const battery_status_t charged = sample(74, 1, 0);
    assert(battery_status_has_percent(charged));
    assert(!battery_status_absent(charged));
    assert(!battery_status_charging(charged));

    const battery_status_t charging = sample(74, 1, 1);
    assert(battery_status_has_percent(charging));
    assert(battery_status_charging(charging));

    const battery_status_t charging_unknown_percent = sample(BATTERY_UNKNOWN, 1, 1);
    assert(!battery_status_has_percent(charging_unknown_percent));
    assert(!battery_status_absent(charging_unknown_percent));
    assert(battery_status_charging(charging_unknown_percent));

    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);
    assert(battery_status_absent(absent));
    assert(!battery_status_has_percent(absent));
    assert(!battery_status_charging(absent));

    const battery_status_t unavailable = sample(BATTERY_UNKNOWN, -1, -1);
    assert(!battery_status_absent(unavailable));
    assert(!battery_status_has_percent(unavailable));
    assert(!battery_status_charging(unavailable));

    const battery_status_t present_unknown = sample(BATTERY_UNKNOWN, 1, -1);
    assert(!battery_status_absent(present_unknown));
    assert(!battery_status_has_percent(present_unknown));
    assert(!battery_status_charging(present_unknown));
}

static void test_timer_starts_after_unknown(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t unknown = sample(BATTERY_UNKNOWN, -1, -1);
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);

    battery_gauge_view_t view = refresh(&icon, unknown, 0, true);
    assert(!view.show_slash && view.show_case && !view.has_percent && !view.absent);

    view = refresh(&icon, unknown, 5000000, true);
    assert(!view.show_slash && view.show_case);

    view = refresh(&icon, absent, 5000000, true);
    assert(view.show_slash && view.show_case && view.absent && !view.has_percent);
    view = refresh(&icon, absent, 14999999, true);
    assert(view.show_slash && view.show_case);
    view = refresh(&icon, absent, 15000000, true);
    assert(!view.show_slash && !view.show_case);
}

static void test_boot_and_no_host_do_not_count(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);
    // A preview during fade-in, then no host and a blank panel.
    refresh(&icon, absent, 7160000, false);
    refresh(&icon, absent, 7240000, false);
    refresh(&icon, absent, 10240000, false);
    assert(!icon.ticking && icon.shown_us == 0);
    assert(refresh(&icon, absent, 20000000, true).show_slash);
    assert(refresh(&icon, absent, 29999999, true).show_slash);
    assert(!refresh(&icon, absent, 30000000, true).show_case);
}

static void test_pause_while_dark(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);

    assert(refresh(&icon, absent, 0, true).show_slash);
    assert(refresh(&icon, absent, 4000000, true).show_slash);

    // Dark screen pauses. Hidden time does not count.
    assert(refresh(&icon, absent, 4000000, false).show_slash);
    assert(refresh(&icon, absent, 64000000, false).show_slash);

    assert(refresh(&icon, absent, 64000000, true).show_slash);
    assert(refresh(&icon, absent, 69999999, true).show_slash);
    battery_gauge_view_t view = refresh(&icon, absent, 70000000, true);
    assert(!view.show_slash && !view.show_case);
}

static void test_wake_does_not_reshow(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);

    assert(refresh(&icon, absent, 0, true).show_slash);
    assert(!refresh(&icon, absent, 10000000, true).show_slash);

    assert(!refresh(&icon, absent, 10000000, false).show_case);
    battery_gauge_view_t view = refresh(&icon, absent, 70000000, true);
    assert(!view.show_slash && !view.show_case);
}

static void test_battery_pull_reshows_icon(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t present = sample(74, 1, 0);
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);

    battery_gauge_view_t view = refresh(&icon, present, 0, true);
    assert(!view.show_slash && view.show_case && view.has_percent && !view.show_bolt);

    view = refresh(&icon, absent, 1000000, true);
    assert(view.show_slash && view.show_case && !view.has_percent);
    assert(refresh(&icon, absent, 10999999, true).show_slash);
    view = refresh(&icon, absent, 11000000, true);
    assert(!view.show_slash && !view.show_case);
}

static void test_insert_shows_percent(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);
    const battery_status_t present = sample(61, 1, 1);

    assert(refresh(&icon, absent, 0, true).show_slash);
    assert(refresh(&icon, absent, 3000000, true).show_slash);

    battery_gauge_view_t view = refresh(&icon, present, 3000000, true);
    assert(!view.show_slash && view.show_case && view.has_percent && view.show_bolt);

    view = refresh(&icon, absent, 4000000, true);
    assert(view.show_slash && view.show_case);
    assert(refresh(&icon, absent, 13999999, true).show_slash);
    view = refresh(&icon, absent, 14000000, true);
    assert(!view.show_slash && !view.show_case);
}

static void test_settings_return_does_not_restart(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);

    assert(refresh(&icon, absent, 0, true).show_slash);
    assert(!refresh(&icon, absent, 10000000, true).show_slash);

    // Settings covers the microphone screen. Leaving it does not restart the timer.
    assert(!refresh(&icon, absent, 12000000, false).show_slash);
    assert(!refresh(&icon, absent, 20000000, true).show_case);

    // Remaining visible time continues if Settings opened before the icon hid.
    icon = (battery_absent_icon_t){0};
    assert(refresh(&icon, absent, 0, true).show_slash);
    assert(refresh(&icon, absent, 4000000, true).show_slash);
    assert(refresh(&icon, absent, 4000000, false).show_slash);
    assert(refresh(&icon, absent, 14000000, false).show_slash);
    assert(refresh(&icon, absent, 14000000, true).show_slash);
    assert(refresh(&icon, absent, 19999999, true).show_slash);
    battery_gauge_view_t view = refresh(&icon, absent, 20000000, true);
    assert(!view.show_slash && !view.show_case);
}

static void test_unavailable_and_charging_without_battery(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t unknown = sample(BATTERY_UNKNOWN, -1, -1);
    const battery_status_t charging_unknown = sample(BATTERY_UNKNOWN, 1, 1);
    const battery_status_t absent_charging = sample(BATTERY_ABSENT, 0, 1);
    const battery_status_t present_charging = sample(40, 1, 1);

    battery_gauge_view_t view = refresh(&icon, unknown, 0, true);
    assert(!view.show_slash && view.show_case && !view.has_percent && !view.absent);
    view = refresh(&icon, unknown, 20000000, true);
    assert(!view.show_slash && view.show_case && !view.absent);

    view = refresh(&icon, charging_unknown, 21000000, true);
    assert(!view.show_slash && view.show_case && view.show_bolt && !view.has_percent);

    icon = (battery_absent_icon_t){0};
    view = refresh(&icon, absent_charging, 22000000, true);
    assert(view.show_slash && view.show_case && view.show_bolt);
    view = refresh(&icon, absent_charging, 32000000, true);
    assert(!view.show_slash && !view.show_case && !view.show_bolt);

    view = refresh(&icon, present_charging, 33000000, true);
    assert(!view.show_slash && view.show_case && view.show_bolt && view.has_percent);
}

static void test_streaming_dim_does_not_reshow(void)
{
    battery_absent_icon_t icon = {0};
    const battery_status_t absent = sample(BATTERY_ABSENT, 0, 0);

    assert(refresh(&icon, absent, 0, true).show_slash);
    assert(!refresh(&icon, absent, 10000000, true).show_slash);
    // Dim keeps the microphone screen visible and does not restart the boot show.
    battery_gauge_view_t view = refresh(&icon, absent, 40000000, true);
    assert(!view.show_slash && !view.show_case);
}

int main(void)
{
    test_mapping();
    test_timer_starts_after_unknown();
    test_boot_and_no_host_do_not_count();
    test_pause_while_dark();
    test_wake_does_not_reshow();
    test_battery_pull_reshows_icon();
    test_insert_shows_percent();
    test_settings_return_does_not_restart();
    test_unavailable_and_charging_without_battery();
    test_streaming_dim_does_not_reshow();
    return 0;
}
