#include <assert.h>

#include "battery.h"

static battery_status_t sample(int8_t percent, int8_t present, int8_t charging)
{
    return (battery_status_t){
        .percent = percent,
        .present = present,
        .charging = charging,
        .vbus_good = 1,
    };
}

int main(void)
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
    return 0;
}
