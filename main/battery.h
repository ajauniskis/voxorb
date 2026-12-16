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

// Starts the background reads on the board's shared I2C bus.
void battery_start(void);
battery_status_t battery_status(void);
// Returns true once per PWR key short press.
bool battery_power_key_pressed(void);
