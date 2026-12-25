#pragma once

// Host-only stand-in for the LVGL calls main/settings.c makes. tests/settings_test.c defines them
// and records parent, hidden, text, state, and event callbacks. Styling is ignored.
#include <stdbool.h>
#include <stdint.h>

typedef struct lv_obj_t lv_obj_t;
typedef struct lv_event_t lv_event_t;
typedef void (*lv_event_cb_t)(lv_event_t *event);
typedef int32_t lv_coord_t;
typedef struct {
    uint32_t value;
} lv_color_t;
typedef struct {
    int unused;
} lv_font_t;
typedef enum {
    LV_ALIGN_TOP_MID,
    LV_ALIGN_LEFT_MID,
    LV_ALIGN_RIGHT_MID,
} lv_align_t;
typedef struct {
    int32_t x;
    int32_t y;
} lv_point_t;
typedef struct {
    int32_t x1;
    int32_t y1;
    int32_t x2;
    int32_t y2;
} lv_area_t;
typedef struct lv_indev_t lv_indev_t;

enum {
    LV_EVENT_CLICKED = 1,
    LV_EVENT_VALUE_CHANGED = 2,
    LV_EVENT_PRESSING = 3,
};
enum {
    LV_STATE_CHECKED = 0x0001,
    LV_PART_MAIN = 0x000000,
    LV_PART_INDICATOR = 0x020000,
    LV_PART_KNOB = 0x030000,
};

#define LV_PCT(x) (x)
#define LV_OPA_COVER 255
#define LV_SYMBOL_REFRESH "R"

extern const lv_font_t lv_font_montserrat_18;
extern const lv_font_t lv_font_montserrat_28;

lv_obj_t *lv_obj_create(lv_obj_t *parent);
lv_obj_t *lv_label_create(lv_obj_t *parent);
lv_obj_t *lv_switch_create(lv_obj_t *parent);
void lv_obj_remove_style_all(lv_obj_t *obj);
void lv_obj_set_size(lv_obj_t *obj, int w, int h);
void lv_obj_align(lv_obj_t *obj, lv_align_t align, lv_coord_t x, lv_coord_t y);
void lv_obj_set_clickable(lv_obj_t *obj, bool clickable);
void lv_obj_set_style_bg_color(lv_obj_t *obj, lv_color_t color, uint32_t selector);
void lv_obj_set_style_bg_opa(lv_obj_t *obj, uint8_t opa, uint32_t selector);
void lv_obj_set_style_radius(lv_obj_t *obj, int radius, uint32_t selector);
void lv_obj_get_coords(const lv_obj_t *obj, lv_area_t *coords);
lv_indev_t *lv_indev_active(void);
void lv_indev_get_point(const lv_indev_t *indev, lv_point_t *point);
void lv_obj_set_style_text_color(lv_obj_t *obj, lv_color_t color, uint32_t selector);
void lv_obj_set_style_text_font(lv_obj_t *obj, const lv_font_t *font, uint32_t selector);
void lv_obj_set_hidden(lv_obj_t *obj, bool hidden);
void lv_obj_add_state(lv_obj_t *obj, uint32_t state);
void lv_obj_invalidate(lv_obj_t *obj);
bool lv_obj_has_state(const lv_obj_t *obj, uint32_t state);
void lv_obj_add_event_cb(lv_obj_t *obj, lv_event_cb_t cb, uint32_t code, void *user_data);
lv_obj_t *lv_event_get_target_obj(lv_event_t *event);
void lv_label_set_text(lv_obj_t *label, const char *text);
void lv_label_set_text_static(lv_obj_t *label, const char *text);
lv_color_t lv_color_black(void);
lv_color_t lv_color_white(void);
lv_color_t lv_color_hex(uint32_t hex);

typedef lv_point_t lv_point_precise_t;
typedef struct lv_layer_t lv_layer_t;
typedef struct {
    lv_point_precise_t p1, p2, *points;
    int point_cnt, width;
    bool round_start, round_end;
    lv_color_t color;
} lv_draw_line_dsc_t;
enum { LV_EVENT_DRAW_MAIN = 4 };
lv_layer_t *lv_event_get_layer(lv_event_t *event);
void lv_draw_line_dsc_init(lv_draw_line_dsc_t *stroke);
void lv_draw_line(lv_layer_t *layer, const lv_draw_line_dsc_t *stroke);
