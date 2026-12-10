#pragma once

// Called before startup, after USB and microphone initialization, and on USB re-enumeration.
void usb_update_start(void);
void usb_update_startup_complete(void);
void usb_update_bus_changed(void);
