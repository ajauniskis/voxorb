#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "settings.h"
#include "settings_store.h"

struct lv_event_t {
    lv_obj_t *target;
};

struct lv_obj_t {
    lv_obj_t *parent;
    bool hidden;
    bool clickable;
    bool checked;
    char text[32];
    uint32_t text_color;
    lv_event_cb_t cbs[4];
    uint32_t codes[4];
    unsigned cb_count;
    int radius;
    uint8_t opacity;
};

const lv_font_t lv_font_montserrat_18 = {0};
const lv_font_t lv_font_montserrat_28 = {0};

// Settings store stand-ins, so the page logic runs without NVS or the display.
static bool stub_boot_muted;
static uint8_t stub_rotation;
static bool stub_voice_mode;
static unsigned stub_voice_writes;
static uint8_t stub_brightness = SETTINGS_BRIGHTNESS_MEDIUM;
bool settings_store_boot_muted(void) { return stub_boot_muted; }
void settings_store_set_boot_muted(bool muted) { stub_boot_muted = muted; }
uint8_t settings_store_rotation(void) { return stub_rotation; }
void settings_store_set_rotation(uint8_t quarter_turns) { stub_rotation = quarter_turns & 3; }
bool settings_store_voice_mode(void) { return stub_voice_mode; }
void settings_store_set_voice_mode(bool voice)
{
    stub_voice_mode = voice;
    ++stub_voice_writes;
}
uint8_t settings_store_brightness(void) { return stub_brightness; }
void settings_store_set_brightness(uint8_t preset) { stub_brightness = preset; }

static indicator_t stub_indicator;
static unsigned indicator_writes;
indicator_t settings_store_indicator(void) { return stub_indicator; }
void settings_store_set_indicator(indicator_t indicator)
{
    stub_indicator = indicator;
    indicator_writes++;
}

static unsigned strokes;
static uint32_t stroke_color;
lv_layer_t *lv_event_get_layer(lv_event_t *event) { (void)event; return NULL; }
void lv_draw_line_dsc_init(lv_draw_line_dsc_t *stroke) { *stroke = (lv_draw_line_dsc_t){0}; }
void lv_draw_line(lv_layer_t *layer, const lv_draw_line_dsc_t *stroke)
{
    (void)layer;
    strokes += stroke->points ? stroke->point_cnt - 1 : 1;
    stroke_color = stroke->color.value;
}

static lv_obj_t objects[48];
static unsigned object_count;

static lv_obj_t *new_object(lv_obj_t *parent)
{
    assert(object_count < sizeof(objects) / sizeof(objects[0]));
    lv_obj_t *obj = &objects[object_count++];
    memset(obj, 0, sizeof(*obj));
    obj->parent = parent;
    return obj;
}

lv_obj_t *lv_obj_create(lv_obj_t *parent) { return new_object(parent); }
lv_obj_t *lv_label_create(lv_obj_t *parent) { return new_object(parent); }
lv_obj_t *lv_switch_create(lv_obj_t *parent) { return new_object(parent); }
void lv_obj_remove_style_all(lv_obj_t *obj) { (void)obj; }
void lv_obj_set_size(lv_obj_t *obj, int w, int h) { (void)obj; (void)w; (void)h; }
void lv_obj_align(lv_obj_t *obj, lv_align_t align, lv_coord_t x, lv_coord_t y) { (void)obj; (void)align; (void)x; (void)y; }
void lv_obj_set_clickable(lv_obj_t *obj, bool clickable) { obj->clickable = clickable; }
void lv_obj_set_style_bg_color(lv_obj_t *obj, lv_color_t color, uint32_t selector)
{
    (void)obj; (void)color; (void)selector;
}
void lv_obj_set_style_bg_opa(lv_obj_t *obj, uint8_t opa, uint32_t selector)
{
    obj->opacity = opa;
    (void)selector;
}
void lv_obj_set_style_radius(lv_obj_t *obj, int radius, uint32_t selector)
{
    (void)obj; (void)radius; (void)selector;
}
void lv_obj_get_coords(const lv_obj_t *obj, lv_area_t *coords)
{
    (void)obj;
    *coords = (lv_area_t){.x1 = 0, .x2 = 168};
}
static lv_indev_t *stub_indev;
static lv_point_t stub_point;
lv_indev_t *lv_indev_active(void) { return stub_indev; }
void lv_indev_get_point(const lv_indev_t *indev, lv_point_t *point)
{
    (void)indev;
    *point = stub_point;
}
void lv_obj_set_style_text_color(lv_obj_t *obj, lv_color_t color, uint32_t selector)
{
    (void)selector;
    obj->text_color = color.value;
}
void lv_obj_set_style_text_font(lv_obj_t *obj, const lv_font_t *font, uint32_t selector)
{
    (void)obj; (void)font; (void)selector;
}
void lv_obj_set_hidden(lv_obj_t *obj, bool hidden) { obj->hidden = hidden; }
void lv_obj_add_state(lv_obj_t *obj, uint32_t state)
{
    if (state == LV_STATE_CHECKED) {
        obj->checked = true;
    }
}
bool lv_obj_has_state(const lv_obj_t *obj, uint32_t state)
{
    return state == LV_STATE_CHECKED && obj->checked;
}
void lv_obj_invalidate(lv_obj_t *obj) { (void)obj; }
void lv_obj_add_event_cb(lv_obj_t *obj, lv_event_cb_t cb, uint32_t code, void *user_data)
{
    (void)user_data;
    assert(obj->cb_count < 4);
    obj->cbs[obj->cb_count] = cb;
    obj->codes[obj->cb_count++] = code;
}
lv_obj_t *lv_event_get_target_obj(lv_event_t *event) { return event->target; }
void lv_label_set_text(lv_obj_t *label, const char *text) { snprintf(label->text, sizeof(label->text), "%s", text); }
void lv_label_set_text_static(lv_obj_t *label, const char *text) { lv_label_set_text(label, text); }
lv_color_t lv_color_black(void) { return (lv_color_t){0}; }
lv_color_t lv_color_white(void) { return (lv_color_t){0xFFFFFF}; }
lv_color_t lv_color_hex(uint32_t hex) { return (lv_color_t){hex}; }

static lv_obj_t *find_text(const char *text)
{
    for (unsigned i = 0; i < object_count; ++i) {
        if (strcmp(objects[i].text, text) == 0) {
            return &objects[i];
        }
    }
    return NULL;
}

enum { PAGE = 1 };

static lv_obj_t *create_page(lv_obj_t **screen)
{
    object_count = 0;
    *screen = new_object(NULL);
    settings_page_create(*screen);
    assert(objects[PAGE].parent == *screen);
    return &objects[PAGE];
}

static void fire(lv_obj_t *obj, uint32_t code)
{
    for (unsigned i = 0; i < obj->cb_count; ++i) {
        if (obj->codes[i] == code) {
            lv_event_t event = {.target = obj};
            obj->cbs[i](&event);
            return;
        }
    }
    assert(0 && "no callback for event");
}

static void test_page_starts_hidden_and_toggles(void)
{
    lv_obj_t *screen;
    lv_obj_t *page = create_page(&screen);
    assert(page->hidden);
    assert(page->clickable); // Taps must not fall through to the mic button underneath.

    settings_page_set_visible(true);
    assert(!page->hidden);
    settings_page_set_visible(false);
    assert(page->hidden);
}

static void test_boot_switch_saves_its_state(void)
{
    lv_obj_t *screen;
    create_page(&screen);
    stub_boot_muted = false;
    lv_obj_t *label = find_text("Boot muted");
    assert(label);
    lv_obj_t *boot_switch = label + 1;
    assert(boot_switch->parent == label->parent);

    boot_switch->checked = true;
    fire(boot_switch, LV_EVENT_VALUE_CHANGED);
    assert(stub_boot_muted);

    boot_switch->checked = false;
    fire(boot_switch, LV_EVENT_VALUE_CHANGED);
    assert(!stub_boot_muted);
}

static void test_rotation_tap_cycles_and_shows_angle(void)
{
    lv_obj_t *screen;
    create_page(&screen);
    stub_rotation = 0;
    lv_obj_t *label = find_text("Rotation");
    assert(label);
    lv_obj_t *value = label + 1;
    assert(value->parent == label->parent);

    const char *expected[] = {"90°", "180°", "270°", "0°"};
    for (unsigned i = 0; i < 4; ++i) {
        fire(label->parent, LV_EVENT_CLICKED);
        assert(stub_rotation == (i + 1) % 4);
        assert(strncmp(value->text, expected[i], strlen(expected[i])) == 0);
    }
}

#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
static void test_mode_is_hidden_without_changing_saved_preference(void)
{
    stub_voice_mode = true;
    stub_voice_writes = 0;
    lv_obj_t *screen;
    create_page(&screen);

    assert(!find_text("Mode"));
    assert(!find_text("Raw"));
    assert(!find_text("Voice"));
    assert(stub_voice_mode);
    assert(stub_voice_writes == 0);
}
#else
static void test_mode_defaults_to_raw_and_saves_voice(void)
{
    lv_obj_t *screen;
    create_page(&screen);
    stub_voice_mode = false;
    stub_voice_writes = 0;

    assert(find_text("Mode"));
    assert(find_text("Raw"));
    assert(find_text("Voice"));
    assert(find_text("Raw")->text_color == 0x000000);
    assert(find_text("Voice")->text_color == 0xA4ADA8);
    assert(!find_text("Raw")->clickable);
    assert(!find_text("Voice")->clickable);

    stub_indev = (lv_indev_t *)&stub_point;
    stub_point.x = 140;
    fire(&objects[5], LV_EVENT_CLICKED);
    assert(stub_voice_mode);
    assert(stub_voice_writes == 1);
    assert(find_text("Raw")->text_color == 0xA4ADA8);
    assert(find_text("Voice")->text_color == 0x000000);

    fire(&objects[5], LV_EVENT_CLICKED);
    assert(stub_voice_mode);
    assert(stub_voice_writes == 1);

    stub_point.x = 20;
    fire(&objects[5], LV_EVENT_CLICKED);
    assert(!stub_voice_mode);
    assert(stub_voice_writes == 2);
    assert(find_text("Raw")->text_color == 0x000000);
    assert(find_text("Voice")->text_color == 0xA4ADA8);
    stub_indev = NULL;
}

static void test_mode_slide_applies_only_when_choice_changes(void)
{
    lv_obj_t *screen;
    create_page(&screen);
    stub_voice_mode = false;
    stub_voice_writes = 0;
    stub_indev = (lv_indev_t *)&stub_point;

    stub_point.x = 140;
    fire(&objects[5], LV_EVENT_PRESSING);
    assert(stub_voice_mode);
    assert(stub_voice_writes == 1);

    fire(&objects[5], LV_EVENT_PRESSING);
    fire(&objects[5], LV_EVENT_PRESSING);
    assert(stub_voice_mode);
    assert(stub_voice_writes == 1);

    stub_point.x = 20;
    fire(&objects[5], LV_EVENT_PRESSING);
    assert(!stub_voice_mode);
    assert(stub_voice_writes == 2);
    stub_indev = NULL;
}
#endif

static void test_zero_touch_flags_match_bsp_and_180_is_identity(void)
{
    const settings_touch_flags_t zero = settings_touch_flags(0);
    assert(!zero.swap_xy && zero.mirror_x && zero.mirror_y);

    const settings_touch_flags_t half = settings_touch_flags(2);
    assert(!half.swap_xy && !half.mirror_x && !half.mirror_y);
}

static void test_missing_or_invalid_brightness_defaults_to_medium(void)
{
    assert(settings_brightness_preset(-1) == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(settings_brightness_preset(3) == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(settings_brightness_preset(SETTINGS_BRIGHTNESS_LOW) == SETTINGS_BRIGHTNESS_LOW);
    assert(settings_brightness_preset(SETTINGS_BRIGHTNESS_MEDIUM) == SETTINGS_BRIGHTNESS_MEDIUM);
    assert(settings_brightness_preset(SETTINGS_BRIGHTNESS_HIGH) == SETTINGS_BRIGHTNESS_HIGH);

    const uint8_t low = settings_brightness_percent(SETTINGS_BRIGHTNESS_LOW);
    const uint8_t medium = settings_brightness_percent(SETTINGS_BRIGHTNESS_MEDIUM);
    const uint8_t high = settings_brightness_percent(SETTINGS_BRIGHTNESS_HIGH);
    assert(low > 0 && low < medium && medium < high && high <= 100);

    const uint8_t dim_low = settings_dim_percent(SETTINGS_BRIGHTNESS_LOW);
    const uint8_t dim_medium = settings_dim_percent(SETTINGS_BRIGHTNESS_MEDIUM);
    const uint8_t dim_high = settings_dim_percent(SETTINGS_BRIGHTNESS_HIGH);
    assert(dim_low > 0 && dim_low <= low);
    assert(dim_medium == dim_high && dim_medium <= medium && dim_medium < high);
}

static void test_brightness_tap_cycles_low_medium_and_high(void)
{
    lv_obj_t *screen;
    stub_brightness = SETTINGS_BRIGHTNESS_MEDIUM;
    create_page(&screen);

    lv_obj_t *label = find_text("Brightness");
    assert(label);
    lv_obj_t *value = label + 1;
    assert(value->parent == label->parent);
    assert(strcmp(value->text, "Medium") == 0);

    const char *expected[] = {"High", "Low", "Medium"};
    const uint8_t presets[] = {
        SETTINGS_BRIGHTNESS_HIGH, SETTINGS_BRIGHTNESS_LOW, SETTINGS_BRIGHTNESS_MEDIUM,
    };
    for (unsigned i = 0; i < 3; ++i) {
        fire(label->parent, LV_EVENT_CLICKED);
        assert(stub_brightness == presets[i]);
        assert(strcmp(value->text, expected[i]) == 0);
    }

    // Existing controls stay present after the new row.
    assert(find_text("Boot muted"));
    assert(find_text("Rotation"));
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
    assert(find_text("Mode"));
#endif
}

static void test_indicator_picker(void)
{
    assert(settings_indicator(-1) == INDICATOR_LINE);
    assert(settings_indicator(INDICATOR_COUNT) == INDICATOR_LINE);
    assert(settings_indicator(255) == INDICATOR_LINE);
    lv_obj_t *screen;
    stub_indicator = INDICATOR_WAVE;
    create_page(&screen);
    lv_obj_t *label = find_text("Indicator");
    assert(label);
    lv_obj_t *choices = label + 2;
    assert(choices[INDICATOR_WAVE].opacity == LV_OPA_COVER);
    const unsigned segments[] = {1, 5, 19};
    for (indicator_t i = 0; i < INDICATOR_COUNT; i++) {
        assert(settings_indicator(i) == i);
        assert(choices[i].clickable);
        fire(&choices[i], LV_EVENT_CLICKED);
        fire(&choices[i], LV_EVENT_CLICKED);
        assert(stub_indicator == i && indicator_writes == i + 1);
        for (indicator_t j = 0; j < INDICATOR_COUNT; j++) {
            assert(choices[j].opacity == (i == j ? LV_OPA_COVER : 0));
            strokes = 0;
            fire(&choices[j], LV_EVENT_DRAW_MAIN);
            assert(strokes == segments[j]);
            assert(stroke_color == (i == j ? 0 : 0xA4ADA8));
        }
    }
}

int main(void)
{
    test_indicator_picker();
    test_page_starts_hidden_and_toggles();
    test_boot_switch_saves_its_state();
    test_rotation_tap_cycles_and_shows_angle();
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    test_mode_is_hidden_without_changing_saved_preference();
#else
    test_mode_defaults_to_raw_and_saves_voice();
    test_mode_slide_applies_only_when_choice_changes();
#endif
    test_zero_touch_flags_match_bsp_and_180_is_identity();
    test_missing_or_invalid_brightness_defaults_to_medium();
    test_brightness_tap_cycles_low_medium_and_high();
    return 0;
}
