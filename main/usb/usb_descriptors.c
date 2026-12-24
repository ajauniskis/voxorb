/*
 * Composite USB descriptors used by every build: UAC microphone (interfaces 0-1). The CDC serial log
 * port (interfaces 2-3) is added only with CONFIG_VOXORB_USB_CDC_LOG (dev builds).
 * The firmware updater uses interface 2 in release builds and 4 in dev builds.
 */
#include <stdio.h>
#include <string.h>

#include "esp_mac.h"

#include "sdkconfig.h"
#include "tusb.h"
#include "uac_descriptors.h"

// With USB_DEVICE_UAC_AS_PART the component hides its ITF enum, its CONFIG_UAC_TUSB_* identity options,
// and the default descriptors. The project defines them here. Keep the identity in sync with sdkconfig.defaults.
enum {
    ITF_NUM_AUDIO_CONTROL = VOXORB_AUDIO_CONTROL_INTERFACE,
    ITF_NUM_AUDIO_STREAMING_MIC,
    ITF_NUM_TOTAL,
};
#define CONFIG_UAC_TUSB_VID 0x303A
#define CONFIG_UAC_TUSB_PID 0x564F
#define CONFIG_UAC_TUSB_MANUFACTURER "Espressif"
#define CONFIG_UAC_TUSB_PRODUCT "VoxOrb"

// Endpoints. Audio IN is EP1 and CDC uses EP2 and EP3. The UAC mic-only descriptor has no feedback EP.
#define EPNUM_AUDIO_IN 0x81
#define EPNUM_CDC_NOTIF 0x82
#define EPNUM_CDC_IN 0x83
#define EPNUM_CDC_OUT 0x02
#define EPNUM_UPDATE_IN 0x84
#define EPNUM_UPDATE_OUT 0x04

// CDC interfaces follow the audio control and microphone streaming interfaces. Dev builds only.
#define ITF_NUM_CDC ITF_NUM_TOTAL
#if CONFIG_VOXORB_USB_CDC_LOG
#define ITF_NUM_UPDATE (ITF_NUM_TOTAL + 2)
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_VENDOR_DESC_LEN + CFG_TUD_AUDIO * TUD_AUDIO_DEVICE_DESC_LEN + TUD_CDC_DESC_LEN)
#else
#define ITF_NUM_UPDATE ITF_NUM_TOTAL
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_VENDOR_DESC_LEN + CFG_TUD_AUDIO * TUD_AUDIO_DEVICE_DESC_LEN)
#endif

tusb_desc_device_t const desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    // Interface association descriptors (IAD) are used by both the audio and CDC functions.
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = CONFIG_UAC_TUSB_VID,
    .idProduct = CONFIG_UAC_TUSB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

uint8_t const *tud_descriptor_device_cb(void)
{
    return (uint8_t const *)&desc_device;
}

uint8_t const desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_UPDATE + 1, 0, CONFIG_TOTAL_LEN, 0x00, 100),
    TUD_AUDIO_DESCRIPTOR(ITF_NUM_AUDIO_CONTROL, 4, 0x00, EPNUM_AUDIO_IN, 0x00),
#if CONFIG_VOXORB_USB_CDC_LOG
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, 5, EPNUM_CDC_NOTIF, 8, EPNUM_CDC_OUT, EPNUM_CDC_IN, 64),
#endif
    9, TUSB_DESC_INTERFACE, ITF_NUM_UPDATE, 0, 2, TUSB_CLASS_VENDOR_SPECIFIC, 0x56, 1, 6,
    7, TUSB_DESC_ENDPOINT, EPNUM_UPDATE_OUT, TUSB_XFER_BULK, U16_TO_U8S_LE(64), 0,
    7, TUSB_DESC_ENDPOINT, EPNUM_UPDATE_IN, TUSB_XFER_BULK, U16_TO_U8S_LE(64), 0,
};

_Static_assert(sizeof(desc_configuration) == CONFIG_TOTAL_LEN, "USB configuration descriptor length");

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return desc_configuration;
}

static char serial_number[13];
char const *string_desc_arr[] = {
    (const char[]) {0x09, 0x04}, // 0: English (0x0409)
    CONFIG_UAC_TUSB_MANUFACTURER, // 1
    CONFIG_UAC_TUSB_PRODUCT, // 2
    serial_number, // 3
    "usb uac", // 4
    "VoxOrb logs", // 5
    "VoxOrb firmware update", // 6
};

static uint16_t desc_str[32];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    uint8_t chr_count;

    if (index == 0) {
        memcpy(&desc_str[1], string_desc_arr[0], 2);
        chr_count = 1;
    } else {
        if (index >= sizeof(string_desc_arr) / sizeof(string_desc_arr[0])) {
            return NULL;
        }
        if (index == 3 && serial_number[0] == '\0') {
            uint8_t mac[6];
            if (esp_efuse_mac_get_default(mac) != ESP_OK) {
                return NULL;
            }
            snprintf(serial_number, sizeof(serial_number), "%02X%02X%02X%02X%02X%02X",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        }
        const char *str = string_desc_arr[index];
        chr_count = (uint8_t)strlen(str);
        if (chr_count > 31) {
            chr_count = 31;
        }
        for (uint8_t i = 0; i < chr_count; i++) {
            desc_str[1 + i] = str[i];
        }
    }

    desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
    return desc_str;
}
