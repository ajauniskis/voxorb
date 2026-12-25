#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    BATTERY_UNKNOWN = -2,
    BATTERY_ABSENT = -1,
};

typedef struct {
    int8_t percent;
    // Independent PMIC readings. Negative means unavailable.
    int8_t present;
    int8_t charging;
    int8_t vbus_good;
} battery_status_t;

// Gauge mapping from the latest PMIC sample. Charging stays independent of percent.
static inline bool battery_status_absent(battery_status_t status)
{
    return status.present == 0 || status.percent == BATTERY_ABSENT;
}

static inline bool battery_status_has_percent(battery_status_t status)
{
    return status.percent >= 0 && status.percent <= 100;
}

static inline bool battery_status_charging(battery_status_t status)
{
    return status.charging > 0;
}

// Starts the background reads on the board's shared I2C bus.
void battery_start(void);
battery_status_t battery_status(void);
// Asks the poll task for a fresh PMIC sample on its next cycle.
void battery_request_refresh(void);
// Returns true once per PWR key short press.
bool battery_power_key_pressed(void);
