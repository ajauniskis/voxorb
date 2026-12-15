#pragma once

#include <stdbool.h>

#include "lvgl.h"

// Creates the empty settings page under parent, hidden by default. Call with the LVGL lock held.
void settings_page_create(lv_obj_t *parent);
// Shows or hides the settings page. Call with the LVGL lock held.
void settings_page_set_visible(bool visible);
