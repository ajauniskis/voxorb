#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool swap_xy;
    bool mirror_x;
    bool mirror_y;
} settings_touch_flags_t;

typedef enum {
    INDICATOR_LINE = 0,
    INDICATOR_BARS = 1,
    INDICATOR_WAVE = 2,
    INDICATOR_COUNT,
} indicator_t;

static inline indicator_t settings_indicator(int saved)
{
    return saved >= 0 && saved < INDICATOR_COUNT ? (indicator_t)saved : INDICATOR_LINE;
}

indicator_t settings_store_indicator(void);
void settings_store_set_indicator(indicator_t indicator);

enum {
    SETTINGS_BRIGHTNESS_LOW = 0,
    SETTINGS_BRIGHTNESS_MEDIUM = 1,
    SETTINGS_BRIGHTNESS_HIGH = 2,
};

// Missing or unknown saved values use Medium so an upgrade stays readable.
static inline uint8_t settings_brightness_preset(int saved)
{
    return saved == SETTINGS_BRIGHTNESS_LOW || saved == SETTINGS_BRIGHTNESS_HIGH
               ? (uint8_t)saved
               : SETTINGS_BRIGHTNESS_MEDIUM;
}

// Provisional panel levels. Confirm Low stays readable on the physical AMOLED.
static inline uint8_t settings_brightness_percent(uint8_t preset)
{
    static const uint8_t percent[] = {40, 70, 100};
    return percent[settings_brightness_preset(preset)];
}

// Provisional streaming-dim level. Cap at the selected brightness so Low never brightens.
static inline uint8_t settings_dim_percent(uint8_t preset)
{
    const uint8_t selected = settings_brightness_percent(preset);
    const uint8_t dim = 20;
    return dim < selected ? dim : selected;
}

// Touch flags for a rotation in clockwise quarter turns. Index 0 matches the BSP's startup flags.
// Derived from the panel's MADCTL bits (MV swaps, MX and MY mirror) and the touch driver, which
// mirrors before it swaps. Verify on the board: tap each corner after every rotation.
static inline settings_touch_flags_t settings_touch_flags(uint8_t quarter_turns)
{
    static const settings_touch_flags_t flags[] = {
        {false, true, true},   // 0 degrees
        {true, false, true},   // 90 degrees
        {false, false, false}, // 180 degrees
        {true, true, false},   // 270 degrees
    };
    return flags[quarter_turns & 3];
}

// Loads saved settings from NVS. Call before the UI or the microphone starts.
void settings_store_init(void);
// Applies the saved Raw/Voice Mode. Call after USB starts so Voice init cannot block enumeration.
void settings_store_apply_audio_mode(void);
bool settings_store_boot_muted(void);
void settings_store_set_boot_muted(bool muted);
bool settings_store_voice_mode(void);
void settings_store_set_voice_mode(bool voice);
uint8_t settings_store_rotation(void);
// Saves the rotation and applies it to the panel. Call with the display started.
void settings_store_set_rotation(uint8_t quarter_turns);
// Applies the saved rotation to the panel and touch. Call with the display started.
void settings_store_apply_display(void);
uint8_t settings_store_brightness(void);
// Saves the Low/Medium/High preset and applies it to the panel.
void settings_store_set_brightness(uint8_t preset);
// Applies the selected normal brightness. Call with the display started.
void settings_store_apply_brightness(void);
// Dims to the readable streaming level without changing the saved preset.
void settings_store_apply_dim_brightness(void);
// Sets panel brightness to zero without changing the saved preset.
void settings_store_blank_display(void);

// Effective boot preferences in NVS (including defaults), or -1 on a read error.
void settings_store_read_saved(int *boot_muted, int *rotation, int *voice_mode, int *brightness, int *indicator);
