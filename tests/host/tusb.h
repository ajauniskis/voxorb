#pragma once

// Host-only stand-in for the TinyUSB state main/usb/usb_host.c reads. tests/usb_host_test.c defines
// these and sets the answers.
#include <stdbool.h>

bool tud_connected(void);
bool tud_mounted(void);
bool tud_suspended(void);
bool tud_ready(void);
