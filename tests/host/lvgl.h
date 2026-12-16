#pragma once

// Host-only stand-in for the LVGL calls main/settings.c makes. tests/settings_test.c defines them
// and records parent, hidden, and text. Styling is ignored.
#include <stdbool.h>
#include <stdint.h>

typedef struct lv_obj_t lv_obj_t;
typedef struct {
    uint32_t value;
} lv_color_t;
typedef struct {
    int unused;
} lv_font_t;

#define LV_PCT(x) (x)
#define LV_OPA_COVER 255
#define LV_PART_MAIN 0

extern const lv_font_t lv_font_montserrat_28;

lv_obj_t *lv_obj_create(lv_obj_t *parent);
lv_obj_t *lv_label_create(lv_obj_t *parent);
void lv_obj_remove_style_all(lv_obj_t *obj);
void lv_obj_set_size(lv_obj_t *obj, int w, int h);
void lv_obj_set_clickable(lv_obj_t *obj, bool clickable);
void lv_obj_set_style_bg_color(lv_obj_t *obj, lv_color_t color, uint32_t selector);
void lv_obj_set_style_bg_opa(lv_obj_t *obj, uint8_t opa, uint32_t selector);
void lv_obj_set_style_text_color(lv_obj_t *obj, lv_color_t color, uint32_t selector);
void lv_obj_set_style_text_font(lv_obj_t *obj, const lv_font_t *font, uint32_t selector);
void lv_obj_set_hidden(lv_obj_t *obj, bool hidden);
void lv_obj_center(lv_obj_t *obj);
void lv_label_set_text_static(lv_obj_t *label, const char *text);
lv_color_t lv_color_black(void);
lv_color_t lv_color_white(void);
