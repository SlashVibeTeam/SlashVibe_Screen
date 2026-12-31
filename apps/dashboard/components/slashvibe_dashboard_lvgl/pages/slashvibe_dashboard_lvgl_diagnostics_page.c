#include "slashvibe_dashboard_lvgl_diagnostics_page.h"

#include <string.h>

#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static lv_obj_t *create_label(lv_obj_t *parent,
                              const lv_font_t *font,
                              uint32_t color)
{
    lv_obj_t *label = sv_lvgl_create(
        parent, SV_LVGL_CREATE_LABEL);
    if(label == NULL) return NULL;
    lv_obj_remove_style_all(label);
    lv_obj_set_style_text_font(label, font_or_default(font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
    lv_label_set_text(label, "");
    return label;
}

static void style_root(lv_obj_t *root)
{
    lv_obj_set_size(root, SV_DASHBOARD_LVGL_SCREEN_W,
                    SV_DASHBOARD_LVGL_SCREEN_H);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
}

static bool cache_text(char *cache, size_t capacity, const char *text)
{
    if(cache == NULL || capacity == 0U) return false;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return false;
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    return true;
}

static void set_cached_label(lv_obj_t *label,
                             char *cache,
                             size_t capacity,
                             const char *text)
{
    if(label != NULL && cache_text(cache, capacity, text)) {
        lv_label_set_text(label, cache);
    }
}

bool sv_dashboard_lvgl_diagnostics_page_create(
    sv_dashboard_lvgl_diagnostics_page_t *page,
    lv_obj_t *parent,
    const lv_font_t *title_font,
    const lv_font_t *label_font,
    const lv_font_t *value_font)
{
    static const char *const names[SV_DASHBOARD_DIAGNOSTICS_ROW_COUNT] = {
        "Frame", "HostLink", "Snapshot", "RX Activity", "Parse Errors",
        "Firmware",
    };
    if(page == NULL || parent == NULL) return false;
    memset(page, 0, sizeof(*page));
    page->title_font = title_font;
    page->label_font = label_font;
    page->value_font = value_font;
    page->root = plain_object(parent);
    if(page->root == NULL) return false;
    style_root(page->root);
    lv_obj_t *title = create_label(page->root, title_font,
                                   SV_DASHBOARD_LVGL_COLOR_TEXT);
    lv_obj_t *breadcrumb = create_label(page->root, label_font,
                                        SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY);
    if(title == NULL || breadcrumb == NULL) return false;
    lv_label_set_text(title, "Diagnostics");
    lv_label_set_text(breadcrumb, "Diagnostics / Device");
    lv_obj_set_pos(title, 30, 24);
    lv_obj_set_size(title, 500, 44);
    lv_obj_set_pos(breadcrumb, 30, 72);
    lv_obj_set_size(breadcrumb, 600, 32);
    for(uint8_t index = 0U; index < SV_DASHBOARD_DIAGNOSTICS_ROW_COUNT; ++index) {
        sv_dashboard_lvgl_diagnostics_row_t *row = &page->rows[index];
        row->container = plain_object(page->root);
        if(row->container == NULL) return false;
        lv_obj_set_pos(row->container, SV_DASHBOARD_LVGL_DIAGNOSTICS_ROW_X,
                       SV_DASHBOARD_LVGL_DIAGNOSTICS_ROW_Y +
                           index * SV_DASHBOARD_LVGL_DIAGNOSTICS_ROW_STEP);
        lv_obj_set_size(row->container, SV_DASHBOARD_LVGL_DIAGNOSTICS_ROW_W,
                        SV_DASHBOARD_LVGL_DIAGNOSTICS_ROW_H);
        lv_obj_set_style_radius(row->container,
                                SV_DASHBOARD_LVGL_DIAGNOSTICS_ROW_RADIUS, 0);
        lv_obj_set_style_bg_color(row->container,
                                  lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW), 0);
        lv_obj_set_style_bg_opa(row->container, LV_OPA_COVER, 0);
        row->label = create_label(row->container, label_font,
                                  SV_DASHBOARD_LVGL_COLOR_TEXT);
        row->value_box = plain_object(row->container);
        if(row->label == NULL || row->value_box == NULL) return false;
        lv_label_set_text(row->label, names[index]);
        lv_obj_set_pos(row->label, 18, 10);
        lv_obj_set_size(row->label, SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_X - 50, 32);
        lv_obj_set_pos(row->value_box, SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_X,
                       SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_Y);
        lv_obj_set_size(row->value_box, SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_W,
                        SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_H);
        lv_obj_set_style_radius(row->value_box,
                                SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_RADIUS, 0);
        lv_obj_set_style_bg_color(
            row->value_box,
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_DIAGNOSTICS_VALUE_BG_PROVISIONAL),
            0);
        lv_obj_set_style_bg_opa(row->value_box, LV_OPA_COVER, 0);
        row->value = create_label(row->value_box, value_font,
                                  SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY);
        if(row->value == NULL) return false;
        lv_label_set_long_mode(row->value, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(row->value, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(row->value, 12, 4);
        lv_obj_set_size(row->value, SV_DASHBOARD_LVGL_DIAGNOSTICS_VALUE_W - 24,
                        26);
    }
    lv_obj_add_flag(page->root, LV_OBJ_FLAG_HIDDEN);
    return true;
}

void sv_dashboard_lvgl_diagnostics_page_render(
    sv_dashboard_lvgl_diagnostics_page_t *page,
    const sv_diagnostics_projection_t *presentation)
{
    if(page == NULL || presentation == NULL || page->root == NULL) return;
    const char *values[SV_DASHBOARD_DIAGNOSTICS_ROW_COUNT] = {
        presentation->frame, presentation->hostlink, presentation->snapshot,
        presentation->rx_activity, presentation->errors, presentation->firmware,
    };
    for(uint8_t index = 0U; index < SV_DASHBOARD_DIAGNOSTICS_ROW_COUNT; ++index) {
        set_cached_label(page->rows[index].value,
                         page->rows[index].value_text,
                         sizeof(page->rows[index].value_text), values[index]);
    }
    page->revision = presentation->revision;
}

lv_obj_t *sv_dashboard_lvgl_diagnostics_page_root(
    const sv_dashboard_lvgl_diagnostics_page_t *page)
{
    return page != NULL ? page->root : NULL;
}

void sv_dashboard_lvgl_diagnostics_page_deinit(
    sv_dashboard_lvgl_diagnostics_page_t *page)
{
    if(page == NULL) return;
    if(page->root != NULL) lv_obj_delete(page->root);
    memset(page, 0, sizeof(*page));
}
