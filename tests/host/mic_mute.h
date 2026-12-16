#pragma once

// Host-only stand-in for main/mic_mute.h, which needs FreeRTOS and the ESP codec. tests/usb_host_test.c
// defines the functions usb_host.c calls.
void mic_mute_wait_for_host(void);
void mic_mute_notify_host(void);
