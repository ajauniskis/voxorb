#pragma once

#include <stdbool.h>

typedef struct {
    bool connected;
    bool mounted;
    bool suspended;
    // Mounted and not suspended. The UI and mute use this, so a silent bus reset shows up live.
    bool ready;
} usb_host_state_t;

// Snapshot of the live TinyUSB state, for the debug report.
usb_host_state_t usb_host_state(void);
// Mounted and not suspended. The UI and mute use this, so a silent bus reset shows up live.
bool usb_host_ready(void);
// TinyUSB reports the device as mounted, even while suspended. OTA gating uses this.
bool usb_host_mounted(void);
// Bumped on every mount and unmount. OTA drops uploads that straddle a bus change.
unsigned usb_host_epoch(void);
// Starts the mute notify task. Call after mic_mute_init().
void usb_host_start(void);
