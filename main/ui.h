#pragma once

#include "sdkconfig.h"
#include "screen_policy.h"

// Starts the AMOLED and touch UI, which follows the USB connection state.
void ui_start(void);
void ui_boot_finish(boot_result_t result);

#if CONFIG_VOXORB_USB_CDC_LOG
#include "lvgl.h"
#include "settings_store.h"

typedef struct {
    const char *active_screen;
    const char *mic_mode;
    bool streaming_cue;
    bool dimmed;
    int meter_width;
    bool waiting_for_host_mute;
    char battery_label[4];
    bool battery_absent;
    bool battery_charging;
    settings_snapshot_t settings;
} ui_debug_state_t;

bool ui_debug_get_state(ui_debug_state_t *state);
bool ui_debug_power_press(void);
bool ui_debug_tap(int x, int y);

// On success the caller frees image->data after sending the snapshot.
bool ui_debug_snapshot(lv_draw_buf_t *image);
#endif
