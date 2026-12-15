#pragma once

// Host-only stand-in. tests/usb_host_test.c defines it.
#include <stdint.h>

int64_t esp_timer_get_time(void);
