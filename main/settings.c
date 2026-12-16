#include "settings.h"

static lv_obj_t *s_settings_page;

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

    // Child of the page, so it shows and hides with it.
    lv_obj_t *label = lv_label_create(s_settings_page);
    lv_label_set_text_static(label, "Coming soon");
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
    lv_obj_center(label);
}

void settings_page_set_visible(bool visible)
{
    lv_obj_set_hidden(s_settings_page, !visible);
}
