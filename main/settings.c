#include "settings.h"

#include <stdio.h>

#include "sdkconfig.h"
#include "settings_store.h"

static lv_obj_t *s_settings_page;
static lv_obj_t *s_boot_switch;
static lv_obj_t *s_rotation_value;
static lv_obj_t *s_brightness_value;
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
static lv_obj_t *s_mode_track;
static lv_obj_t *s_mode_knob;
static lv_obj_t *s_mode_raw;
static lv_obj_t *s_mode_voice;
#endif

static void show_rotation(void)
{
    char text[16];
    snprintf(text, sizeof(text), "%u°  %s", settings_store_rotation() * 90u, LV_SYMBOL_REFRESH);
    lv_label_set_text(s_rotation_value, text);
}

#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
static void show_mode(void)
{
    const bool voice = settings_store_voice_mode();
    lv_obj_align(s_mode_knob, voice ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, 0, 0);
    // Labels sit above the knob, so the covered name has to switch to black to stay readable.
    lv_obj_set_style_text_color(s_mode_raw, voice ? lv_color_hex(0xA4ADA8) : lv_color_black(), 0);
    lv_obj_set_style_text_color(s_mode_voice, voice ? lv_color_black() : lv_color_hex(0xA4ADA8), 0);
}

static void apply_mode(bool voice)
{
    if (settings_store_voice_mode() != voice) {
        settings_store_set_voice_mode(voice);
    }
    show_mode();
}

static void mode_slid(lv_event_t *event)
{
    (void)event;
    lv_indev_t *indev = lv_indev_active();
    if (!indev) {
        return;
    }
    lv_point_t point;
    lv_area_t coords;
    lv_indev_get_point(indev, &point);
    lv_obj_get_coords(s_mode_track, &coords);
    apply_mode(point.x >= (coords.x1 + coords.x2) / 2);
}
#endif

static void boot_muted_changed(lv_event_t *event)
{
    lv_obj_t *toggle = lv_event_get_target_obj(event);
    settings_store_set_boot_muted(lv_obj_has_state(toggle, LV_STATE_CHECKED));
}

static void rotation_clicked(lv_event_t *event)
{
    (void)event;
    settings_store_set_rotation((settings_store_rotation() + 1) % 4);
    show_rotation();
    // The panel turns but LVGL only redraws changed areas, so the old layout would stay behind.
    lv_obj_invalidate(s_settings_page);
}

static lv_obj_t *create_label(lv_obj_t *parent, const char *text, lv_align_t align, lv_coord_t y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text_static(label, text);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
    lv_obj_align(label, align, 0, y);
    return label;
}

static lv_obj_t *create_row(lv_obj_t *page, lv_coord_t y)
{
    lv_obj_t *row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 386, 60);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    return row;
}

static lv_obj_t *s_choices[INDICATOR_COUNT];

static void draw_indicator_icon(lv_event_t *event)
{
    lv_obj_t *choice = lv_event_get_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(choice, &area);
    const int x = area.x1 + 35;
    const int y = area.y1 + 23;
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_draw_line_dsc_t stroke;
    lv_draw_line_dsc_init(&stroke);
    stroke.color = choice == s_choices[settings_store_indicator()] ? lv_color_black() : lv_color_hex(0xA4ADA8);
    stroke.width = 4;
    stroke.round_start = stroke.round_end = true;
    if (choice == s_choices[INDICATOR_LINE]) {
        stroke.p1 = (lv_point_precise_t){x - 17, y};
        stroke.p2 = (lv_point_precise_t){x + 17, y};
        lv_draw_line(layer, &stroke);
    } else if (choice == s_choices[INDICATOR_BARS]) {
        static const int heights[] = {4, 10, 6, 13, 5};
        for (int i = 0; i < 5; i++) {
            stroke.p1 = (lv_point_precise_t){x - 16 + 8 * i, y - heights[i]};
            stroke.p2 = (lv_point_precise_t){x - 16 + 8 * i, y + heights[i]};
            lv_draw_line(layer, &stroke);
        }
    } else {
        static const int offsets[] = {0, 0, -2, -7, -9, -7, 0, 6, 8, 6, 0, -6, -8, -6, 0, 6, 7, 3, 0, 0};
        lv_point_precise_t points[sizeof(offsets) / sizeof(offsets[0])];
        stroke.point_cnt = sizeof(points) / sizeof(points[0]);
        for (int i = 0; i < stroke.point_cnt; i++) {
            points[i] = (lv_point_precise_t){x - 19 + 2 * i, y + offsets[i]};
        }
        stroke.points = points;
        lv_draw_line(layer, &stroke);
    }
}

static void show_indicator(void)
{
    for (indicator_t i = 0; i < INDICATOR_COUNT; i++) {
        lv_obj_set_style_bg_opa(s_choices[i], i == settings_store_indicator() ? LV_OPA_COVER : 0, 0);
    }
}

static void indicator_clicked(lv_event_t *event)
{
    for (indicator_t i = 0; i < INDICATOR_COUNT; i++) {
        if (lv_event_get_target_obj(event) == s_choices[i] && i != settings_store_indicator()) {
            settings_store_set_indicator(i);
            show_indicator();
            return;
        }
    }
}

static void create_indicator_row(lv_coord_t y)
{
    lv_obj_t *row = create_row(s_settings_page, y);
    create_label(row, "Indicator", LV_ALIGN_LEFT_MID, 0);
    lv_obj_t *track = lv_obj_create(row);
    lv_obj_remove_style_all(track);
    lv_obj_set_size(track, 210, 46);
    lv_obj_align(track, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(track, lv_color_hex(0x262E29), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(track, 23, 0);
    for (indicator_t i = 0; i < INDICATOR_COUNT; i++) {
        lv_obj_t *choice = s_choices[i] = lv_obj_create(track);
        lv_obj_remove_style_all(choice);
        lv_obj_set_size(choice, 70, 46);
        lv_obj_align(choice, LV_ALIGN_LEFT_MID, 70 * i, 0);
        lv_obj_set_clickable(choice, true);
        lv_obj_set_style_radius(choice, 23, 0);
        lv_obj_set_style_bg_color(choice, lv_color_hex(0x55E994), 0);
        lv_obj_add_event_cb(choice, draw_indicator_icon, LV_EVENT_DRAW_MAIN, NULL);
        lv_obj_add_event_cb(choice, indicator_clicked, LV_EVENT_CLICKED, NULL);
    }
    show_indicator();
}

static void show_brightness(void)
{
    static const char *names[] = {"Low", "Medium", "High"};
    lv_label_set_text_static(s_brightness_value, names[settings_store_brightness()]);
}

static void brightness_clicked(lv_event_t *event)
{
    (void)event;
    settings_store_set_brightness((settings_store_brightness() + 1) % 3);
    show_brightness();
}

void settings_page_create(lv_obj_t *parent)
{
    s_settings_page = lv_obj_create(parent);
    lv_obj_remove_style_all(s_settings_page);
    // Swallow taps so they don't reach the mic button or no-host handler underneath.
    lv_obj_set_clickable(s_settings_page, true);
    lv_obj_set_size(s_settings_page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_settings_page, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_settings_page, LV_OPA_COVER, 0);
    lv_obj_set_hidden(s_settings_page, true);

    // Children of the page, so they show and hide with it.
    create_label(s_settings_page, "Settings", LV_ALIGN_TOP_MID, 36);

    lv_coord_t row_y = 146;
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
    lv_obj_t *mode_row = create_row(s_settings_page, 86);
    lv_obj_set_size(mode_row, 332, 60);
    create_label(mode_row, "Mode", LV_ALIGN_LEFT_MID, 0);
    s_mode_track = lv_obj_create(mode_row);
    lv_obj_remove_style_all(s_mode_track);
    lv_obj_set_size(s_mode_track, 168, 40);
    lv_obj_align(s_mode_track, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_mode_track, lv_color_hex(0x262E29), 0);
    lv_obj_set_style_bg_opa(s_mode_track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_mode_track, 20, 0);
    lv_obj_set_clickable(s_mode_track, true);
    s_mode_knob = lv_obj_create(s_mode_track);
    lv_obj_remove_style_all(s_mode_knob);
    lv_obj_set_size(s_mode_knob, 84, 40);
    lv_obj_set_style_bg_color(s_mode_knob, lv_color_hex(0x55E994), 0);
    lv_obj_set_style_bg_opa(s_mode_knob, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_mode_knob, 20, 0);
    lv_obj_set_clickable(s_mode_knob, true);
    s_mode_raw = create_label(s_mode_track, "Raw", LV_ALIGN_LEFT_MID, 0);
    lv_obj_set_style_text_font(s_mode_raw, &lv_font_montserrat_18, 0);
    lv_obj_align(s_mode_raw, LV_ALIGN_LEFT_MID, 16, 0);
    s_mode_voice = create_label(s_mode_track, "Voice", LV_ALIGN_RIGHT_MID, 0);
    lv_obj_set_style_text_font(s_mode_voice, &lv_font_montserrat_18, 0);
    lv_obj_align(s_mode_voice, LV_ALIGN_RIGHT_MID, -12, 0);
    show_mode();
    lv_obj_add_event_cb(s_mode_track, mode_slid, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_mode_knob, mode_slid, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_mode_track, mode_slid, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(s_mode_knob, mode_slid, LV_EVENT_CLICKED, NULL);
#endif

    create_indicator_row(row_y);
    row_y += 60;
    lv_obj_t *brightness_row = create_row(s_settings_page, row_y);
    create_label(brightness_row, "Brightness", LV_ALIGN_LEFT_MID, 0);
    s_brightness_value = create_label(brightness_row, "", LV_ALIGN_RIGHT_MID, 0);
    lv_obj_set_style_text_color(s_brightness_value, lv_color_hex(0x55E994), 0);
    show_brightness();
    lv_obj_add_event_cb(brightness_row, brightness_clicked, LV_EVENT_CLICKED, NULL);
    row_y += 60;

    lv_obj_t *boot_row = create_row(s_settings_page, row_y);
    create_label(boot_row, "Boot muted", LV_ALIGN_LEFT_MID, 0);
    s_boot_switch = lv_switch_create(boot_row);
    lv_obj_set_size(s_boot_switch, 72, 40);
    lv_obj_align(s_boot_switch, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_boot_switch, lv_color_hex(0x262E29), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_boot_switch, lv_color_hex(0x55E994), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_boot_switch, lv_color_hex(0xA4ADA8), LV_PART_KNOB);
    lv_obj_set_style_bg_color(s_boot_switch, lv_color_black(), LV_PART_KNOB | LV_STATE_CHECKED);
    if (settings_store_boot_muted()) {
        lv_obj_add_state(s_boot_switch, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(s_boot_switch, boot_muted_changed, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *rotation_row = create_row(s_settings_page, row_y + 60);
    lv_obj_set_size(rotation_row, 326, 60);
    create_label(rotation_row, "Rotation", LV_ALIGN_LEFT_MID, 0);
    s_rotation_value = create_label(rotation_row, "", LV_ALIGN_RIGHT_MID, 0);
    lv_obj_set_style_text_color(s_rotation_value, lv_color_hex(0x55E994), 0);
    show_rotation();
    lv_obj_add_event_cb(rotation_row, rotation_clicked, LV_EVENT_CLICKED, NULL);
}

void settings_page_set_visible(bool visible)
{
    lv_obj_set_hidden(s_settings_page, !visible);
}
