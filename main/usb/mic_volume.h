#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOXORB_AUDIO_CONTROL_INTERFACE 0
#define VOXORB_MIC_FEATURE_UNIT 2
#define VOXORB_MIC_VOLUME_SELECTOR 2

// UAC2 setup packet and control payloads use little-endian wire order.
size_t mic_volume_get(const uint8_t setup[8], uint8_t response[8]);
bool mic_volume_set(const uint8_t setup[8], const uint8_t *payload);
