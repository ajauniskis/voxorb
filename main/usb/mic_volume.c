#include "mic_volume.h"
#include "audio_capture.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#ifndef CONFIG_VOXORB_DIAGNOSTIC_STEREO
#define CONFIG_VOXORB_DIAGNOSTIC_STEREO 0
#endif

enum {
    CLASS_INTERFACE_IN = 0xa1,
    CLASS_INTERFACE_OUT = 0x21,
    CONTROL_CUR = 1,
    CONTROL_RANGE = 2,
};

static unsigned read_le16(const uint8_t *bytes)
{
    return bytes[0] | ((unsigned)bytes[1] << 8);
}

static void write_le16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = value & 0xff;
    bytes[1] = value >> 8;
}

static bool is_master_volume(const uint8_t setup[8], uint8_t request_type)
{
    return !CONFIG_VOXORB_DIAGNOSTIC_STEREO && setup[0] == request_type &&
           setup[2] == 0 && setup[3] == VOXORB_MIC_VOLUME_SELECTOR &&
           setup[4] == VOXORB_AUDIO_CONTROL_INTERFACE && setup[5] == VOXORB_MIC_FEATURE_UNIT;
}

size_t mic_volume_get(const uint8_t setup[8], uint8_t response[8])
{
    if (!is_master_volume(setup, CLASS_INTERFACE_IN) || read_le16(setup + 6) == 0) {
        return 0;
    }
    switch (setup[1]) {
    case CONTROL_CUR:
        write_le16(response, audio_capture_volume());
        return 2;
    case CONTROL_RANGE:
        write_le16(response, 1);
        write_le16(response + 2, AUDIO_CAPTURE_VOLUME_MIN);
        write_le16(response + 4, AUDIO_CAPTURE_VOLUME_MAX);
        write_le16(response + 6, AUDIO_CAPTURE_VOLUME_STEP);
        return 8;
    default:
        return 0;
    }
}

bool mic_volume_set(const uint8_t setup[8], const uint8_t *payload)
{
    return is_master_volume(setup, CLASS_INTERFACE_OUT) &&
           setup[1] == CONTROL_CUR && read_le16(setup + 6) == 2 && payload &&
           audio_capture_set_volume((int16_t)read_le16(payload));
}
