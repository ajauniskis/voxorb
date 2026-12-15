#pragma once

#include <stdbool.h>

// Mounted and not suspended. The UI and mute use this, so a silent bus reset shows up live.
bool usb_host_ready(void);
// TinyUSB reports the device as mounted, even while suspended. OTA gating uses this.
bool usb_host_mounted(void);
// Bumped on every mount and unmount. OTA drops uploads that straddle a bus change.
unsigned usb_host_epoch(void);
