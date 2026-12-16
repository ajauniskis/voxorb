#include <assert.h>
#include <stdint.h>

#include "screen_policy.h"

static screen_view_t refresh(screen_policy_t *policy, int64_t now, bool host, bool touch,
                             uint32_t idle_ms, audio_capture_meter_t meter)
{
    return screen_policy_refresh(policy, now, host, touch, idle_ms, meter);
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
    return 0;
}
