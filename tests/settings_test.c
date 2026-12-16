#include <assert.h>
#include <string.h>

#include "settings.h"

struct lv_obj_t {
    lv_obj_t *parent;
    bool hidden;
    bool clickable;
    const char *text;
};

const lv_font_t lv_font_montserrat_28 = {0};

static lv_obj_t objects[4];
static unsigned object_count;

static lv_obj_t *new_object(lv_obj_t *parent)
{
    assert(object_count < sizeof(objects) / sizeof(objects[0]));
    lv_obj_t *obj = &objects[object_count++];
    obj->parent = parent;
    return obj;
}

lv_obj_t *lv_obj_create(lv_obj_t *parent) { return new_object(parent); }
lv_obj_t *lv_label_create(lv_obj_t *parent) { return new_object(parent); }
void lv_obj_remove_style_all(lv_obj_t *obj) { (void)obj; }
void lv_obj_set_size(lv_obj_t *obj, int w, int h) { (void)obj; (void)w; (void)h; }
void lv_obj_set_clickable(lv_obj_t *obj, bool clickable) { obj->clickable = clickable; }
void lv_obj_set_style_bg_color(lv_obj_t *obj, lv_color_t color, uint32_t selector)
{
    (void)obj; (void)color; (void)selector;
}
void lv_obj_set_style_bg_opa(lv_obj_t *obj, uint8_t opa, uint32_t selector)
{
    (void)obj; (void)opa; (void)selector;
}
void lv_obj_set_style_text_color(lv_obj_t *obj, lv_color_t color, uint32_t selector)
{
    (void)obj; (void)color; (void)selector;
}
void lv_obj_set_style_text_font(lv_obj_t *obj, const lv_font_t *font, uint32_t selector)
{
    (void)obj; (void)font; (void)selector;
}
void lv_obj_set_hidden(lv_obj_t *obj, bool hidden) { obj->hidden = hidden; }
void lv_obj_center(lv_obj_t *obj) { (void)obj; }
void lv_label_set_text_static(lv_obj_t *label, const char *text) { label->text = text; }
lv_color_t lv_color_black(void) { return (lv_color_t){0}; }
lv_color_t lv_color_white(void) { return (lv_color_t){0xFFFFFF}; }

// settings_page_create() makes the page first and its label second.
static void create_page(lv_obj_t **screen, lv_obj_t **page, lv_obj_t **label)
{
    object_count = 0;
    *screen = new_object(NULL);
    settings_page_create(*screen);
    *page = &objects[1];
    *label = &objects[2];
    assert((*page)->parent == *screen);
    assert((*label)->parent == *page);
}

static void test_page_starts_hidden_with_coming_soon_label(void)
{
    lv_obj_t *screen, *page, *label;
    create_page(&screen, &page, &label);
    assert(page->hidden);
    assert(page->clickable); // Taps must not fall through to the mic button underneath.
    assert(strcmp(label->text, "Coming soon") == 0);
}

static void test_show_and_hide_toggle_page(void)
{
    lv_obj_t *screen, *page, *label;
    create_page(&screen, &page, &label);

    settings_page_set_visible(true);
    assert(!page->hidden);
    assert(!label->hidden);

    settings_page_set_visible(false);
    assert(page->hidden);

    settings_page_set_visible(true);
    assert(!page->hidden);
}

int main(void)
{
    test_page_starts_hidden_with_coming_soon_label();
    test_show_and_hide_toggle_page();
    return 0;
}
