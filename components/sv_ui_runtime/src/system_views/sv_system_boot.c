#include "sv_system_boot.h"

#include <string.h>

#include "sv_system_brand.h"
#include "sv_lvgl_create.h"
#include "sv_screen_geometry.h"

enum {
    SCREEN_W = SV_SCREEN_VISIBLE_W,
    SCREEN_H = SV_SCREEN_H,
    RECOVERY_WORDMARK_Y_OFFSET = -62,
};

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

static const lv_font_t *font_or_default(const lv_font_t *font)
{
    return font != NULL ? font : LV_FONT_DEFAULT;
}

static void copy_text(char *destination,
                      size_t capacity,
                      const char *source)
{
    if(destination == NULL || capacity == 0U) return;
    if(source == NULL) source = "";
    size_t length = strlen(source);
    if(length >= capacity) length = capacity - 1U;
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static lv_obj_t *create_center_label(lv_obj_t *parent,
                                     const lv_font_t *font,
                                     int32_t y,
                                     int32_t width,
                                     uint32_t color)
{
    lv_obj_t *label = sv_lvgl_create(
        parent, SV_LVGL_CREATE_LABEL);
    if(label == NULL) return NULL;
    lv_obj_remove_style_all(label);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(label, font_or_default(font), 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    lv_label_set_text(label, "");
    return label;
}

static void set_recovery_content(
    sv_system_boot_t *view,
    const sv_system_boot_presentation_t *presentation)
{
    bool visible = presentation != NULL && presentation->recovery_notice;
    copy_text(view->recovery_title_text,
              sizeof(view->recovery_title_text),
              visible ? presentation->recovery_title : "");
    copy_text(view->recovery_detail_text,
              sizeof(view->recovery_detail_text),
              visible ? presentation->recovery_detail : "");
    lv_label_set_text(view->recovery_title, view->recovery_title_text);
    lv_label_set_text(view->recovery_detail, view->recovery_detail_text);
    if(visible) {
        lv_obj_clear_flag(view->recovery_title, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(view->recovery_detail, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(view->recovery_title, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(view->recovery_detail, LV_OBJ_FLAG_HIDDEN);
    }

    int32_t y = (SCREEN_H - SV_SYSTEM_BOOT_WORDMARK_H) / 2;
    if(visible) y += RECOVERY_WORDMARK_Y_OFFSET;
    lv_obj_set_pos(view->slash,
                   (SCREEN_W - SV_SYSTEM_BOOT_WORDMARK_W) / 2,
                   y);
    lv_obj_set_pos(view->wordmark,
                   (SCREEN_W - SV_SYSTEM_BOOT_WORDMARK_W) / 2,
                   y);
}

bool sv_system_boot_init(
    sv_system_boot_t *view,
    lv_obj_t *parent,
    const sv_system_boot_config_t *config)
{
    if(view == NULL || parent == NULL) return false;
    memset(view, 0, sizeof(*view));
    if(config != NULL) view->config = *config;

    view->root = plain_object(parent);
    if(view->root == NULL) return false;
    lv_obj_set_pos(view->root, 0, 0);
    lv_obj_set_size(view->root, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(view->root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(view->root, LV_OPA_COVER, 0);

    view->wordmark = sv_lvgl_create(
        view->root, SV_LVGL_CREATE_IMAGE);
    if(view->wordmark == NULL) goto fail;
    lv_obj_remove_style_all(view->wordmark);
    lv_image_set_src(view->wordmark, sv_system_brand_wordmark());
    lv_obj_set_pos(view->wordmark,
                   (SCREEN_W - SV_SYSTEM_BOOT_WORDMARK_W) / 2,
                   (SCREEN_H - SV_SYSTEM_BOOT_WORDMARK_H) / 2);
    lv_obj_set_style_image_opa(view->wordmark, LV_OPA_TRANSP, 0);

    view->slash = sv_lvgl_create(
        view->root, SV_LVGL_CREATE_IMAGE);
    if(view->slash == NULL) goto fail;
    lv_obj_remove_style_all(view->slash);
    lv_image_set_src(view->slash, sv_system_brand_slash());
    lv_obj_set_pos(view->slash,
                   (SCREEN_W - SV_SYSTEM_BOOT_WORDMARK_W) / 2,
                   (SCREEN_H - SV_SYSTEM_BOOT_WORDMARK_H) / 2);
    lv_obj_set_style_image_opa(view->slash, LV_OPA_TRANSP, 0);

    view->recovery_title = create_center_label(
        view->root,
        view->config.recovery_title_font,
        22,
        480,
        0xF5F8FA);
    view->recovery_detail = create_center_label(
        view->root,
        view->config.recovery_detail_font,
        62,
        520,
        0x91AEBC);
    if(view->recovery_title == NULL || view->recovery_detail == NULL) goto fail;
    lv_obj_add_flag(view->recovery_title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view->recovery_detail, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view->root, LV_OBJ_FLAG_HIDDEN);
    view->initialized = true;
    return true;

fail:
    lv_obj_delete(view->root);
    memset(view, 0, sizeof(*view));
    return false;
}

bool sv_system_boot_show(
    sv_system_boot_t *view,
    const sv_system_boot_presentation_t *presentation,
    uint32_t now_ms)
{
    if(view == NULL || !view->initialized || view->active) return false;
    view->started_at_ms = now_ms;
    view->exit_requested_elapsed_ms = 0U;
    view->exit_requested = false;
    view->active = true;
    set_recovery_content(view, presentation);
    lv_obj_clear_flag(view->root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(view->root);
    sv_system_boot_step(view, now_ms);
    return true;
}

void sv_system_boot_request_exit(
    sv_system_boot_t *view,
    uint32_t now_ms)
{
    if(view == NULL || !view->active || view->exit_requested) return;
    view->exit_requested = true;
    view->exit_requested_elapsed_ms = now_ms - view->started_at_ms;
    sv_system_boot_step(view, now_ms);
}

void sv_system_boot_step(
    sv_system_boot_t *view,
    uint32_t now_ms)
{
    if(view == NULL || !view->active) return;
    uint32_t elapsed_ms = now_ms - view->started_at_ms;
    view->frame = sv_system_boot_motion_frame(
        elapsed_ms,
        view->config.reduced_motion,
        view->exit_requested,
        view->exit_requested_elapsed_ms);
    lv_obj_set_style_image_opa(view->slash, view->frame.slash_opacity, 0);
    lv_obj_set_style_image_opa(
        view->wordmark, view->frame.wordmark_opacity, 0);
    lv_obj_set_style_bg_opa(view->root, view->frame.background_opacity, 0);
    lv_obj_set_style_text_opa(
        view->recovery_title, view->frame.wordmark_opacity, 0);
    lv_obj_set_style_text_opa(
        view->recovery_detail, view->frame.wordmark_opacity, 0);
    if(view->frame.phase == SV_SYSTEM_BOOT_MOTION_COMPLETE) {
        view->active = false;
        lv_obj_add_flag(view->root, LV_OBJ_FLAG_HIDDEN);
    }
}

bool sv_system_boot_is_complete(
    const sv_system_boot_t *view)
{
    return view != NULL && view->initialized && !view->active &&
           view->frame.phase == SV_SYSTEM_BOOT_MOTION_COMPLETE;
}

void sv_system_boot_destroy(sv_system_boot_t *view)
{
    if(view == NULL) return;
    if(view->root != NULL && lv_obj_is_valid(view->root)) {
        lv_obj_delete(view->root);
    }
    memset(view, 0, sizeof(*view));
}
