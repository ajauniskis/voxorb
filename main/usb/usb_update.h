#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sdkconfig.h"

// Called before startup, after USB and microphone initialization, and on USB re-enumeration.
void usb_update_start(void);
void usb_update_startup_complete(void);
void usb_update_bus_changed(void);

#if CONFIG_VOXORB_USB_CDC_LOG
uint32_t usb_update_boot_id(void);
bool usb_update_reserve_restart(void);
void usb_restart_after_disconnect(void) __attribute__((noreturn));
#endif
