#include "sv_system_ota.h"

#include <string.h>

#include "sv_system_brand.h"
#include "sv_lvgl_create.h"
#include "sv_screen_geometry.h"
enum {
    SYSTEM_SCREEN_W = SV_SCREEN_VISIBLE_W,
    SYSTEM_SCREEN_H = SV_SCREEN_H,
    SYSTEM_OTA_TEXT = 0xFFFFFF,
    SYSTEM_OTA_SECONDARY_TEXT = 0xCCCCCC,
    SYSTEM_OTA_PROGRESS = 0x4EAFFF,
};

enum {
    OTA_WORDMARK_Y = 116,
    OTA_TITLE_Y = 204,
    OTA_STATUS_Y = 246,
    OTA_BAR_Y = 291,
    OTA_PERCENT_Y = 310,
    OTA_BAR_W = 300,
    OTA_BAR_H = 6,
};

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_CLICKABLE);
    return object;
}

static lv_obj_t *center_label(lv_obj_t *parent,
                              const lv_font_t *font,
                              int32_t y,
                              int32_t width,
                              uint32_t color)
{
    lv_obj_t *label = sv_lvgl_create(
        parent, SV_LVGL_CREATE_LABEL);
    if(label == NULL) return NULL;
    lv_obj_remove_style_all(label);
    lv_obj_set_pos(label, (SYSTEM_SCREEN_W - width) / 2, y);
    lv_obj_set_size(label, width, 40);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(label, font_or_default(font), 0);
    lv_obj_set_style_text_letter_space(label, 0, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_label_set_text(label, "");
    return label;
}

static void set_cached_label(lv_obj_t *label,
                             char *cache,
                             size_t capacity,
                             const char *text)
{
    if(label == NULL || cache == NULL || capacity == 0U) return;
    if(text == NULL) text = "";
    if(strcmp(cache, text) == 0) return;
    size_t length = strlen(text);
    if(length >= capacity) length = capacity - 1U;
    memcpy(cache, text, length);
    cache[length] = '\0';
    lv_label_set_text(label, cache);
}

bool sv_system_ota_init(
    sv_system_ota_t *view,
    lv_obj_t *parent,
    const sv_system_ota_config_t *config)
{
    if(view == NULL || parent == NULL) return false;
    memset(view, 0, sizeof(*view));
    if(config != NULL) view->config = *config;

    view->root = plain_object(parent);
    if(view->root == NULL) return false;
    lv_obj_set_pos(view->root, 0, 0);
    lv_obj_set_size(view->root,
                    SYSTEM_SCREEN_W,
                    SYSTEM_SCREEN_H);
    lv_obj_set_style_bg_color(view->root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(view->root, LV_OPA_COVER, 0);

    view->wordmark = sv_lvgl_create(
        view->root, SV_LVGL_CREATE_IMAGE);
    if(view->wordmark == NULL) goto fail;
    lv_obj_remove_style_all(view->wordmark);
    lv_image_set_src(view->wordmark, sv_system_brand_wordmark());
    lv_obj_align(view->wordmark, LV_ALIGN_TOP_MID, 0, OTA_WORDMARK_Y);

    view->title = center_label(view->root,
                               view->config.title_font,
                               OTA_TITLE_Y,
                               420,
                               SYSTEM_OTA_TEXT);
    if(view->title == NULL) goto fail;
    lv_label_set_text(view->title, "Firmware update");
    view->status = center_label(view->root,
                                view->config.status_font,
                                OTA_STATUS_Y,
                                520,
                                SYSTEM_OTA_SECONDARY_TEXT);
    if(view->status == NULL) goto fail;

    view->bar = sv_lvgl_create(
        view->root, SV_LVGL_CREATE_BAR);
    if(view->bar == NULL) goto fail;
    lv_obj_remove_style_all(view->bar);
    lv_obj_set_pos(view->bar,
                   (SYSTEM_SCREEN_W - OTA_BAR_W) / 2,
                   OTA_BAR_Y);
    lv_obj_set_size(view->bar, OTA_BAR_W, OTA_BAR_H);
    lv_obj_set_style_bg_color(view->bar, lv_color_hex(0x172435), 0);
    lv_obj_set_style_bg_opa(view->bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(view->bar, 3, 0);
    lv_obj_set_style_bg_color(view->bar,
                              lv_color_hex(SYSTEM_OTA_PROGRESS),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(view->bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(view->bar, 3, LV_PART_INDICATOR);
    lv_bar_set_range(view->bar, 0, 100);
    lv_bar_set_value(view->bar, 0, LV_ANIM_OFF);

    view->percent = center_label(view->root,
                                 view->config.percent_font,
                                 OTA_PERCENT_Y,
                                 180,
                                 SYSTEM_OTA_SECONDARY_TEXT);
    if(view->percent == NULL) goto fail;
    view->last_percent = -1;
    lv_obj_add_flag(view->root, LV_OBJ_FLAG_HIDDEN);
    view->initialized = true;
    return true;

fail:
    lv_obj_delete(view->root);
    memset(view, 0, sizeof(*view));
    return false;
}

bool sv_system_ota_render(
    sv_system_ota_t *view,
    const sv_system_ota_presentation_t *presentation)
{
    if(view == NULL || !view->initialized) return false;
    sv_system_ota_view_model_t model;
    if(!sv_system_ota_present(presentation, &model)) return false;
    if(!model.visible) {
        sv_system_ota_hide(view);
        return true;
    }

    set_cached_label(view->title,
                     view->title_text,
                     sizeof(view->title_text),
                     model.title);
    set_cached_label(view->status,
                     view->status_text,
                     sizeof(view->status_text),
                     model.status);
    set_cached_label(view->percent,
                     view->percent_text,
                     sizeof(view->percent_text),
                     model.percent_text);
    if(view->last_percent != model.percent) {
        lv_bar_set_value(view->bar, model.percent, LV_ANIM_OFF);
        view->last_percent = model.percent;
    }
    if(model.progress_visible) {
        lv_obj_clear_flag(view->bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(view->percent, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(view->bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(view->percent, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_clear_flag(view->root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(view->root);
    view->active = true;
    return true;
}

void sv_system_ota_hide(sv_system_ota_t *view)
{
    if(view == NULL || !view->initialized) return;
    lv_obj_add_flag(view->root, LV_OBJ_FLAG_HIDDEN);
    view->active = false;
    view->last_percent = -1;
}

void sv_system_ota_destroy(sv_system_ota_t *view)
{
    if(view == NULL) return;
    if(view->root != NULL && lv_obj_is_valid(view->root)) {
        lv_obj_delete(view->root);
    }
    memset(view, 0, sizeof(*view));
}
