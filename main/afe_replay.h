#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Process one recorded 48 kHz stereo take with a named ESP-SR AFE config.
// Writes 16 kHz mono PCM to out_samples and returns the sample count, or 0 on failure.
size_t afe_replay_process(const char *config, const int16_t *stereo_48k, size_t frames,
                          int16_t *out_samples, size_t out_capacity, char *error, size_t error_size);
