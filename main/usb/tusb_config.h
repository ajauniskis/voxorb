/*
 * Composite TinyUSB config used by every build. The CDC class is enabled only with
 * CONFIG_VOXORB_USB_CDC_LOG (dev builds). Based on the usb_device_uac component's tusb/tusb_config.h.
 */
#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "sdkconfig.h"

// The ESP32-S3 has four non-control IN endpoints. CDC uses two of them.
#if !CONFIG_VOXORB_USB_CDC_LOG
#define CFG_TUD_AUDIO_ENABLE_INTERRUPT_EP 1
// Reuse CDC's notification address. TinyUSB maps ESP32-S3 IN endpoint n to FIFO n (0–4).
#define VOXORB_AUDIO_STATUS_EP 0x82
#endif
#include "tusb_config_uac.h" // From usb_device_uac: audio class settings and descriptor macros.

#include "mic_volume.h"

#define CFG_TUSB_RHPORT0_MODE OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED

#ifndef CFG_TUSB_MCU
#error CFG_TUSB_MCU must be defined
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_FREERTOS
#endif

#ifndef ESP_PLATFORM
#define ESP_PLATFORM 1
#endif

#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG 0
#endif

#if TU_CHECK_MCU(OPT_MCU_ESP32S2, OPT_MCU_ESP32S3, OPT_MCU_ESP32P4, OPT_MCU_ESP32S31, OPT_MCU_ESP32H4)
#define CFG_TUSB_OS_INC_PATH freertos/
#endif

#define CFG_TUD_ENABLED 1

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

#ifndef CFG_TUD_ENDPOINT0_SIZE
#define CFG_TUD_ENDPOINT0_SIZE 64
#endif

// CDC serial log port, dev builds only. Full speed packet size, small buffers. Log writes never block.
#define CFG_TUD_CDC CONFIG_VOXORB_USB_CDC_LOG
#define CFG_TUD_CDC_RX_BUFSIZE 4096
#define CFG_TUD_CDC_TX_BUFSIZE 512
#define CFG_TUD_CDC_EP_BUFSIZE 64

#define CFG_TUD_VENDOR 1
#define CFG_TUD_VENDOR_RX_BUFSIZE 4096
#define CFG_TUD_VENDOR_TX_BUFSIZE 256
#define CFG_TUD_VENDOR_EPSIZE 64

#ifdef __cplusplus
}
#endif

#endif /* _TUSB_CONFIG_H_ */
