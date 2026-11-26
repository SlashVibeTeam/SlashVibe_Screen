#include "slashvibe_dashboard_lvgl_effects.h"

#include <stddef.h>
#include <string.h>

#include "sv_lvgl_create.h"

#ifdef SLASHVIBE_DASHBOARD_LVGL_FAULT_TEST
void sv_dashboard_lvgl_test_mark_selection_layer(void);
#endif
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

LV_IMAGE_DECLARE(slashvibe_img_status_glow_halo_a8_32);
LV_IMAGE_DECLARE(slashvibe_img_status_glow_core_a8_12);


static lv_obj_t *plain_effect_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(
        parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static lv_obj_t *effect_image(lv_obj_t *parent,
                              const lv_image_dsc_t *source)
{
    lv_obj_t *image = sv_lvgl_create(
        parent, SV_LVGL_CREATE_IMAGE);
    if(image == NULL || source == NULL) return NULL;
    lv_obj_remove_style_all(image);
    lv_image_set_src(image, source);
    lv_obj_set_size(image, source->header.w, source->header.h);
    lv_obj_clear_flag(image, LV_OBJ_FLAG_SCROLLABLE);
    return image;
}

static void apply_breath_level(sv_dashboard_lvgl_status_glow_t *glow,
                               lv_opa_t level)
{
    if(glow == NULL || glow->halo == NULL || glow->breath_level == level) {
        return;
    }
    glow->breath_level = level;
    lv_obj_set_style_image_opa(glow->halo, level, 0);
}

static void position_status_glow(sv_dashboard_lvgl_status_glow_t *glow,
                                 int32_t center_x,
                                 int32_t center_y)
{
    lv_obj_set_pos(glow->root,
                   center_x - SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE / 2,
                   center_y - SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE / 2);
    glow->center_x = center_x;
    glow->center_y = center_y;
}

bool sv_dashboard_lvgl_status_glow_create_centered(
    sv_dashboard_lvgl_status_glow_t *glow,
    lv_obj_t *parent,
    int32_t center_x,
    int32_t center_y)
{
    if(glow == NULL || parent == NULL) return false;
    memset(glow, 0, sizeof(*glow));

    glow->root = plain_effect_object(parent);
    if(glow->root == NULL) return false;
    lv_obj_set_size(glow->root,
                    SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE,
                    SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE);
    lv_obj_add_flag(glow->root, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    glow->halo = effect_image(glow->root,
                              &slashvibe_img_status_glow_halo_a8_32);
    if(glow->halo == NULL) goto fail;
    lv_obj_set_pos(glow->halo, 0, 0);
    lv_image_set_scale(glow->halo, SV_DASHBOARD_LVGL_MARKER_HALO_SCALE);
    glow->halo_scale = SV_DASHBOARD_LVGL_MARKER_HALO_SCALE;
    glow->core = effect_image(glow->root,
                              &slashvibe_img_status_glow_core_a8_12);
    if(glow->core == NULL) goto fail;
    lv_obj_set_pos(
        glow->core,
        (SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE -
         SV_DASHBOARD_LVGL_MARKER_CORE_SIZE) / 2,
        (SV_DASHBOARD_LVGL_MARKER_GLOW_SIZE -
         SV_DASHBOARD_LVGL_MARKER_CORE_SIZE) / 2);
    lv_image_set_scale(glow->core, SV_DASHBOARD_LVGL_MARKER_CORE_SCALE);
    glow->core_scale = SV_DASHBOARD_LVGL_MARKER_CORE_SCALE;
    position_status_glow(glow, center_x, center_y);
    lv_obj_set_style_image_recolor(glow->core, lv_color_white(), 0);
    lv_obj_set_style_image_recolor_opa(glow->core, LV_OPA_COVER, 0);
    lv_obj_set_style_image_opa(glow->core, LV_OPA_COVER, 0);
    glow->breath_min = SV_DASHBOARD_LVGL_STATUS_BREATH_MIN_OPA;
    glow->breath_max = SV_DASHBOARD_LVGL_STATUS_BREATH_MAX_OPA;
    glow->breath_rest = SV_DASHBOARD_LVGL_STATUS_BREATH_REST_OPA;
    apply_breath_level(glow, SV_DASHBOARD_LVGL_STATUS_BREATH_REST_OPA);
    return true;

fail:
    lv_obj_delete(glow->root);
    memset(glow, 0, sizeof(*glow));
    return false;
}

void sv_dashboard_lvgl_status_glow_set_center(
    sv_dashboard_lvgl_status_glow_t *glow,
    int32_t center_x,
    int32_t center_y)
{
    if(glow == NULL || glow->root == NULL || glow->halo == NULL ||
       glow->core == NULL ||
       (glow->center_x == center_x && glow->center_y == center_y)) {
        return;
    }
    position_status_glow(glow, center_x, center_y);
}

void sv_dashboard_lvgl_status_glow_set_scale(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint16_t halo_scale,
    uint16_t core_scale)
{
    if(glow == NULL || glow->halo == NULL || glow->core == NULL) return;
    if(glow->halo_scale != halo_scale) {
        lv_image_set_scale(glow->halo, halo_scale);
        glow->halo_scale = halo_scale;
    }
    if(glow->core_scale != core_scale) {
        lv_image_set_scale(glow->core, core_scale);
        glow->core_scale = core_scale;
    }
}

void sv_dashboard_lvgl_status_glow_set_color(
    sv_dashboard_lvgl_status_glow_t *glow,
    lv_color_t color)
{
    if(glow == NULL || glow->halo == NULL) return;

    lv_obj_set_style_image_recolor(glow->halo, color, 0);
    lv_obj_set_style_image_recolor_opa(glow->halo, LV_OPA_COVER, 0);
    apply_breath_level(glow, glow->breath_level);
}

void sv_dashboard_lvgl_status_glow_set_deformation(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint16_t scale_x_q8, uint16_t scale_y_q8, lv_opa_t opacity)
{
    if(glow == NULL || glow->halo == NULL || glow->core == NULL) return;
    lv_image_set_scale_x(glow->halo, (glow->halo_scale * (uint32_t)scale_x_q8 + 128U) / 256U);
    lv_image_set_scale_y(glow->halo, (glow->halo_scale * (uint32_t)scale_y_q8 + 128U) / 256U);
    lv_image_set_scale_x(glow->core, (glow->core_scale * (uint32_t)scale_x_q8 + 128U) / 256U);
    lv_image_set_scale_y(glow->core, (glow->core_scale * (uint32_t)scale_y_q8 + 128U) / 256U);
    lv_obj_set_style_image_opa(glow->halo, (glow->breath_level * (uint32_t)opacity) / 255U, 0);
    lv_obj_set_style_image_opa(glow->core, opacity, 0);
}

void sv_dashboard_lvgl_status_glow_configure_breathing(
    sv_dashboard_lvgl_status_glow_t *glow,
    const sv_dashboard_lvgl_status_breathing_profile_t *profile,
    uint8_t row_index,
    bool reduced_motion)
{
    if(glow == NULL || glow->halo == NULL) return;

    sv_dashboard_lvgl_status_breathing_profile_t resolved = {
        .period_ms = SV_DASHBOARD_LVGL_STATUS_BREATH_PERIOD_MS,
        .row_phase_step_ms = SV_DASHBOARD_LVGL_STATUS_BREATH_ROW_PHASE_MS,
        .min_halo_opa = SV_DASHBOARD_LVGL_STATUS_BREATH_MIN_OPA,
        .max_halo_opa = SV_DASHBOARD_LVGL_STATUS_BREATH_MAX_OPA,
        .reduced_motion_opa = SV_DASHBOARD_LVGL_STATUS_BREATH_REST_OPA,
        .synchronize_rows = false,
    };
    if(profile != NULL) resolved = *profile;
    if(resolved.period_ms < 240U) resolved.period_ms = 240U;
    if(resolved.max_halo_opa < resolved.min_halo_opa) {
        lv_opa_t swap = resolved.min_halo_opa;
        resolved.min_halo_opa = resolved.max_halo_opa;
        resolved.max_halo_opa = swap;
    }
    glow->breath_min = resolved.min_halo_opa;
    glow->breath_max = resolved.max_halo_opa;
    glow->breath_rest = resolved.reduced_motion_opa;
    glow->breath_reduced_motion = reduced_motion ||
        !SV_DASHBOARD_LVGL_PERIODIC_GLOW_ENABLED;
    glow->breath_period_ms = resolved.period_ms;
    glow->breath_elapsed_ms = !resolved.synchronize_rows ?
        (uint32_t)row_index * resolved.row_phase_step_ms : 0U;
    glow->breath_clock_initialized = false;
    glow->breath_active = false;
    apply_breath_level(glow, resolved.reduced_motion_opa);
}

void sv_dashboard_lvgl_status_glow_start(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint32_t period_ms,
    uint8_t repeat_count,
    lv_opa_t min_halo_opa,
    lv_opa_t max_halo_opa,
    uint32_t now_ms)
{
    if(glow == NULL || glow->halo == NULL) return;
    glow->breath_period_ms = period_ms;
    glow->breath_repeat_count = repeat_count;
    glow->breath_min = min_halo_opa;
    glow->breath_max = max_halo_opa < min_halo_opa ?
        min_halo_opa : max_halo_opa;
    glow->breath_elapsed_ms = 0U;
    glow->breath_last_ms = now_ms;
    glow->breath_clock_initialized = true;
    glow->breath_active = !glow->breath_reduced_motion && period_ms > 0U &&
                            repeat_count != 0U;
    apply_breath_level(glow, glow->breath_active ? glow->breath_min :
                                                 glow->breath_rest);
}

void sv_dashboard_lvgl_status_glow_stop(
    sv_dashboard_lvgl_status_glow_t *glow)
{
    if(glow == NULL) return;
    glow->breath_active = false;
    glow->breath_clock_initialized = false;
    apply_breath_level(glow, glow->breath_rest);
}

void sv_dashboard_lvgl_status_glow_step(
    sv_dashboard_lvgl_status_glow_t *glow,
    uint32_t now_ms,
    bool periodic_enabled)
{
    if(glow == NULL || !glow->breath_active || glow->breath_period_ms == 0U) {
        return;
    }
    if(!glow->breath_clock_initialized) {
        glow->breath_last_ms = now_ms;
        glow->breath_clock_initialized = true;
    }
    uint32_t delta = now_ms - glow->breath_last_ms;
    glow->breath_last_ms = now_ms;
    if(!periodic_enabled) {
        apply_breath_level(glow, glow->breath_rest);
        return;
    }
    glow->breath_elapsed_ms += delta;
    if(glow->breath_repeat_count != UINT8_MAX) {
        uint32_t total = glow->breath_period_ms * glow->breath_repeat_count;
        if(glow->breath_elapsed_ms >= total) {
            glow->breath_active = false;
            apply_breath_level(glow, glow->breath_rest);
            return;
        }
    }
    uint16_t linear = sv_dashboard_motion_periodic_triangle_q16(
        glow->breath_elapsed_ms, glow->breath_period_ms);
    uint16_t eased = sv_dashboard_motion_ease_q16(
        SV_DASHBOARD_MOTION_EASE_IN_OUT, linear);
    apply_breath_level(
        glow,
        (lv_opa_t)sv_dashboard_motion_lerp(
            glow->breath_min, glow->breath_max, eased));
}

bool sv_dashboard_lvgl_status_glow_is_active(
    const sv_dashboard_lvgl_status_glow_t *glow)
{
    return glow != NULL && glow->breath_active;
}

static lv_obj_t *selection_layer(lv_obj_t *parent,
                                 int32_t width,
                                 int32_t height,
                                 int32_t radius)
{
#if defined(SLASHVIBE_DASHBOARD_LVGL_FAULT_TEST)
    sv_dashboard_lvgl_test_mark_selection_layer();
#endif
    lv_obj_t *layer = plain_effect_object(parent);
    if(layer == NULL) return NULL;
    lv_obj_set_pos(layer, 0, 0);
    lv_obj_set_size(layer, width, height);
    lv_obj_set_style_radius(layer, radius, 0);
    lv_obj_set_style_bg_opa(layer, LV_OPA_TRANSP, 0);
    return layer;
}

static lv_obj_t *selection_halo_layer(lv_obj_t *parent,
                                      int32_t width,
                                      int32_t height,
                                      int32_t radius,
                                      int32_t outset,
                                      int32_t border_width)
{
    lv_obj_t *layer = selection_layer(
        parent,
        width + outset * 2,
        height + outset * 2,
        radius + outset);
    if(layer == NULL) return NULL;
    lv_obj_set_pos(layer, -outset, -outset);
    lv_obj_set_style_border_width(layer, border_width, 0);
    lv_obj_set_style_border_opa(layer, LV_OPA_TRANSP, 0);
    return layer;
}

static lv_opa_t interpolate_opa(lv_opa_t start,
                                lv_opa_t end,
                                uint8_t phase)
{
    return (lv_opa_t)(start +
        (((uint16_t)(end - start) * phase) / LV_OPA_COVER));
}

static void selection_glow_refresh_draw_extent(lv_event_t *event)
{
    if(event == NULL ||
       lv_event_get_code(event) != LV_EVENT_REFR_EXT_DRAW_SIZE) {
        return;
    }
    const sv_dashboard_lvgl_selection_glow_t *glow =
        lv_event_get_user_data(event);
    lv_event_set_ext_draw_size(
        event,
        glow != NULL && glow->transfer_active ?
            SV_DASHBOARD_LVGL_SELECTION_NEAR_HALO_OUTSET :
            SV_DASHBOARD_LVGL_SELECTION_FAR_HALO_OUTSET);
}

static void set_selection_halo_opa(
    sv_dashboard_lvgl_selection_glow_t *glow,
    lv_opa_t opacity)
{
    if(glow == NULL || glow->root == NULL || glow->halo_opa == opacity) return;
    glow->halo_opa = opacity;
    if(glow->far_halo != NULL) {
        lv_obj_set_style_border_opa(glow->far_halo, opacity, 0);
    }
    if(glow->halo != NULL) {
        lv_obj_set_style_border_opa(glow->halo, opacity, 0);
    }
    if(glow->mid_halo != NULL) {
        lv_obj_set_style_border_opa(glow->mid_halo, opacity, 0);
    }
    if(glow->near_halo != NULL) {
        lv_obj_set_style_border_opa(glow->near_halo, opacity, 0);
    }
    if(glow->inner_halo != NULL) {
        lv_obj_set_style_border_opa(glow->inner_halo, opacity, 0);
    }
}

static void apply_selection_phase(sv_dashboard_lvgl_selection_glow_t *glow,
                                  uint8_t phase)
{
    if(glow == NULL || glow->root == NULL) return;

    lv_opa_t halo = interpolate_opa(glow->profile.min_outer_glow_opa,
                                    glow->profile.max_outer_glow_opa,
                                    phase);
    lv_opa_t highlight = interpolate_opa(glow->profile.min_highlight_opa,
                                         glow->profile.max_highlight_opa,
                                         phase);
    set_selection_halo_opa(glow, halo);
    lv_obj_set_style_border_opa(glow->highlight, highlight, 0);
}

bool sv_dashboard_lvgl_selection_glow_create(
    sv_dashboard_lvgl_selection_glow_t *glow,
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    int32_t radius)
{
    if(glow == NULL || parent == NULL || width <= 0 || height <= 0) return false;
    memset(glow, 0, sizeof(*glow));

    glow->root = plain_effect_object(parent);
    if(glow->root == NULL) return false;
    lv_obj_set_pos(glow->root, x, y);
    lv_obj_set_size(glow->root, width, height);
    lv_obj_set_style_radius(glow->root, radius, 0);
    lv_obj_set_style_bg_opa(glow->root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(glow->root, 0, 0);
    glow->radius = radius;
    glow->halo_opa = LV_OPA_TRANSP;
    /* OVERFLOW_VISIBLE controls child clipping, while ext draw size controls
     * the root's own refresh/invalidated area. Both are required: without the
     * latter LVGL clips the straight outer bands to the 740x80 root and only
     * incidental corner pixels survive. */
    lv_obj_add_event_cb(glow->root,
                        selection_glow_refresh_draw_extent,
                        LV_EVENT_REFR_EXT_DRAW_SIZE,
                        glow);
    lv_obj_refresh_ext_draw_size(glow->root);
    lv_obj_add_flag(glow->root, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    /* Five one-pixel, pre-blended retained borders form a bounded RGB565 halo.
     * They move with the crisp outline without invoking software shadows or
     * blending a wide translucent envelope on every V4 frame. */
    glow->far_halo = selection_halo_layer(
        glow->root,
        width,
        height,
        radius,
        SV_DASHBOARD_LVGL_SELECTION_FAR_HALO_OUTSET,
        SV_DASHBOARD_LVGL_SELECTION_FAR_HALO_BORDER_W);
    if(glow->far_halo == NULL) goto fail;

    glow->halo = selection_halo_layer(
        glow->root,
        width,
        height,
        radius,
        SV_DASHBOARD_LVGL_SELECTION_HALO_OUTSET,
        SV_DASHBOARD_LVGL_SELECTION_HALO_BORDER_W);
    if(glow->halo == NULL) goto fail;

    glow->mid_halo = selection_halo_layer(
        glow->root,
        width,
        height,
        radius,
        SV_DASHBOARD_LVGL_SELECTION_MID_HALO_OUTSET,
        SV_DASHBOARD_LVGL_SELECTION_MID_HALO_BORDER_W);
    if(glow->mid_halo == NULL) goto fail;

    glow->near_halo = selection_halo_layer(
        glow->root,
        width,
        height,
        radius,
        SV_DASHBOARD_LVGL_SELECTION_NEAR_HALO_OUTSET,
        SV_DASHBOARD_LVGL_SELECTION_NEAR_HALO_BORDER_W);
    if(glow->near_halo == NULL) goto fail;

    glow->inner_halo = selection_halo_layer(
        glow->root,
        width,
        height,
        radius,
        SV_DASHBOARD_LVGL_SELECTION_INNER_HALO_OUTSET,
        SV_DASHBOARD_LVGL_SELECTION_INNER_HALO_BORDER_W);
    if(glow->inner_halo == NULL) goto fail;

    glow->edge = selection_layer(glow->root, width, height, radius);
    if(glow->edge == NULL) goto fail;
    lv_obj_set_style_border_width(glow->edge,
                                  SV_DASHBOARD_LVGL_SELECTION_BORDER_W,
                                  0);
    lv_obj_set_style_border_opa(glow->edge, LV_OPA_COVER, 0);

    int32_t straight_w = width - radius * 2;
    if(straight_w <= 0) goto fail;
    glow->gradient_top = selection_layer(
        glow->root,
        straight_w,
        SV_DASHBOARD_LVGL_SELECTION_BORDER_W,
        0);
    if(glow->gradient_top == NULL) goto fail;
    lv_obj_set_pos(glow->gradient_top, radius, 0);
    lv_obj_set_style_bg_opa(glow->gradient_top, LV_OPA_COVER, 0);

    glow->gradient_bottom = selection_layer(
        glow->root,
        straight_w,
        SV_DASHBOARD_LVGL_SELECTION_BORDER_W,
        0);
    if(glow->gradient_bottom == NULL) goto fail;
    lv_obj_set_pos(
        glow->gradient_bottom,
        radius,
        height - SV_DASHBOARD_LVGL_SELECTION_BORDER_W);
    lv_obj_set_style_bg_opa(glow->gradient_bottom, LV_OPA_COVER, 0);

    /* The straight gradient strips cannot paint a rounded border arc. Clip a
     * complete retained rounded outline to the left cap so both corners carry
     * the bright edge. The custom halo covers the complete outer radius. */
    const int32_t corner_margin =
        SV_DASHBOARD_LVGL_SELECTION_LEFT_CAP_MARGIN +
        SV_DASHBOARD_LVGL_SELECTION_LEFT_CAP_EXTRA;
    glow->left_corner_clip = selection_layer(
        glow->root,
        corner_margin + radius +
            SV_DASHBOARD_LVGL_SELECTION_LEFT_CAP_EXTRA,
        height + corner_margin * 2,
        0);
    if(glow->left_corner_clip == NULL) goto fail;
    lv_obj_set_pos(glow->left_corner_clip, -corner_margin, -corner_margin);

    glow->left_corner_edge = selection_layer(
        glow->left_corner_clip, width, height, radius);
    if(glow->left_corner_edge == NULL) goto fail;
    lv_obj_set_pos(glow->left_corner_edge, corner_margin, corner_margin);
    lv_obj_set_style_border_width(
        glow->left_corner_edge,
        SV_DASHBOARD_LVGL_SELECTION_BORDER_W,
        0);
    lv_obj_set_style_border_opa(
        glow->left_corner_edge, LV_OPA_COVER, 0);

    glow->highlight = selection_layer(glow->root, width, height, radius);
    if(glow->highlight == NULL) goto fail;
    lv_obj_set_style_border_width(
        glow->highlight,
        SV_DASHBOARD_LVGL_SELECTION_HIGHLIGHT_BORDER_W,
        0);
    lv_obj_set_style_border_side(glow->highlight, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_opa(glow->highlight, LV_OPA_TRANSP, 0);

    glow->selected = false;
    lv_obj_add_flag(glow->root, LV_OBJ_FLAG_HIDDEN);
    sv_dashboard_lvgl_selection_glow_configure_motion(glow, NULL, false);
    return true;

fail:
    lv_obj_delete(glow->root);
    memset(glow, 0, sizeof(*glow));
    return false;
}

void sv_dashboard_lvgl_selection_glow_set_color(
    sv_dashboard_lvgl_selection_glow_t *glow,
    lv_color_t color)
{
    if(glow == NULL || glow->root == NULL) return;

    lv_color_t bright = lv_color_lighten(
        color, SV_DASHBOARD_LVGL_SELECTION_LEFT_LIGHTEN_OPA);
    static const uint8_t halo_color_mix[] = {
        SV_DASHBOARD_LVGL_SELECTION_FAR_COLOR_MIX,
        SV_DASHBOARD_LVGL_SELECTION_OUTER_COLOR_MIX,
        SV_DASHBOARD_LVGL_SELECTION_MID_COLOR_MIX,
        SV_DASHBOARD_LVGL_SELECTION_NEAR_COLOR_MIX,
        SV_DASHBOARD_LVGL_SELECTION_INNER_COLOR_MIX,
    };
    lv_obj_t *halo_layers[] = {
        glow->far_halo,
        glow->halo,
        glow->mid_halo,
        glow->near_halo,
        glow->inner_halo,
    };
    for(uint8_t index = 0U;
        index < SV_DASHBOARD_LVGL_SELECTION_HALO_BAND_COUNT;
        ++index) {
        lv_obj_set_style_border_color(
            halo_layers[index],
            lv_color_mix(color, lv_color_black(), halo_color_mix[index]),
            0);
    }
    lv_color_t dark = lv_color_mix(
        color,
        lv_color_black(),
        SV_DASHBOARD_LVGL_SELECTION_RIGHT_COLOR_MIX);
    lv_obj_set_style_bg_color(glow->gradient_top, bright, 0);
    lv_obj_set_style_bg_grad_color(glow->gradient_top, dark, 0);
    lv_obj_set_style_bg_grad_dir(glow->gradient_top, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_color(glow->gradient_bottom, bright, 0);
    lv_obj_set_style_bg_grad_color(glow->gradient_bottom, dark, 0);
    lv_obj_set_style_bg_grad_dir(glow->gradient_bottom, LV_GRAD_DIR_HOR, 0);

    lv_obj_set_style_border_color(glow->edge, dark, 0);
    lv_obj_set_style_border_color(glow->left_corner_edge, bright, 0);
    lv_obj_set_style_border_color(
        glow->highlight,
        lv_color_lighten(
            color, SV_DASHBOARD_LVGL_SELECTION_HIGHLIGHT_LIGHTEN_OPA),
        0);
}

void sv_dashboard_lvgl_selection_glow_configure_motion(
    sv_dashboard_lvgl_selection_glow_t *glow,
    const sv_dashboard_lvgl_selection_glow_profile_t *profile,
    bool reduced_motion)
{
    if(glow == NULL || glow->root == NULL) return;

    sv_dashboard_lvgl_selection_glow_profile_t resolved = {
        .period_ms = SV_DASHBOARD_LVGL_SELECTION_GLOW_PERIOD_MS,
        .min_outer_glow_opa =
            SV_DASHBOARD_LVGL_SELECTION_GLOW_OUTER_MIN_OPA,
        .max_outer_glow_opa =
            SV_DASHBOARD_LVGL_SELECTION_GLOW_OUTER_MAX_OPA,
        .min_highlight_opa =
            SV_DASHBOARD_LVGL_SELECTION_GLOW_HIGHLIGHT_MIN_OPA,
        .max_highlight_opa =
            SV_DASHBOARD_LVGL_SELECTION_GLOW_HIGHLIGHT_MAX_OPA,
        .reduced_motion_outer_glow_opa =
            SV_DASHBOARD_LVGL_SELECTION_GLOW_REDUCED_OUTER_OPA,
        .reduced_motion_highlight_opa =
            SV_DASHBOARD_LVGL_SELECTION_GLOW_REDUCED_HIGHLIGHT_OPA,
    };
    if(profile != NULL) resolved = *profile;
    if(resolved.period_ms < 240U) resolved.period_ms = 240U;
    if(resolved.max_outer_glow_opa < resolved.min_outer_glow_opa) {
        lv_opa_t swap = resolved.min_outer_glow_opa;
        resolved.min_outer_glow_opa = resolved.max_outer_glow_opa;
        resolved.max_outer_glow_opa = swap;
    }
    if(resolved.max_highlight_opa < resolved.min_highlight_opa) {
        lv_opa_t swap = resolved.min_highlight_opa;
        resolved.min_highlight_opa = resolved.max_highlight_opa;
        resolved.max_highlight_opa = swap;
    }

    glow->profile = resolved;
    glow->reduced_motion = reduced_motion ||
        !SV_DASHBOARD_LVGL_PERIODIC_GLOW_ENABLED;
    if(glow->selected && glow->reduced_motion) {
        set_selection_halo_opa(
            glow, glow->profile.reduced_motion_outer_glow_opa);
        lv_obj_set_style_border_opa(
            glow->highlight,
            glow->profile.reduced_motion_highlight_opa,
            0);
    }
}

void sv_dashboard_lvgl_selection_glow_set_selected(
    sv_dashboard_lvgl_selection_glow_t *glow,
    bool selected)
{
    sv_dashboard_lvgl_selection_glow_set_selected_at(glow, selected, 0U);
}

void sv_dashboard_lvgl_selection_glow_set_selected_at(
    sv_dashboard_lvgl_selection_glow_t *glow,
    bool selected,
    uint32_t now_ms)
{
    if(glow == NULL || glow->root == NULL || glow->selected == selected) {
        return;
    }

    glow->selected = selected;
    if(!selected) {
        glow->motion_clock_initialized = false;
        glow->motion_elapsed_ms = 0U;
        lv_obj_add_flag(glow->root, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_clear_flag(glow->root, LV_OBJ_FLAG_HIDDEN);
    glow->motion_last_ms = now_ms;
    glow->motion_elapsed_ms = 0U;
    glow->motion_clock_initialized = true;
    if(glow->reduced_motion) {
        set_selection_halo_opa(
            glow, glow->profile.reduced_motion_outer_glow_opa);
        lv_obj_set_style_border_opa(
            glow->highlight,
            glow->profile.reduced_motion_highlight_opa,
            0);
    } else {
        apply_selection_phase(glow, 0U);
    }
}

void sv_dashboard_lvgl_selection_glow_set_transfer_active(
    sv_dashboard_lvgl_selection_glow_t *glow,
    bool active)
{
    if(glow == NULL || glow->root == NULL ||
       glow->transfer_active == active) return;

    glow->transfer_active = active;
    /* A moving full-width outline already invalidates its old and new bounds.
     * Keep the two near bands during transfer, then restore the three outer
     * retained bands after settling. */
    lv_obj_t *outer_layers[] = {glow->far_halo, glow->halo, glow->mid_halo};
    for(size_t index = 0U;
        index < sizeof(outer_layers) / sizeof(outer_layers[0]); ++index) {
        if(outer_layers[index] == NULL) continue;
        if(active) lv_obj_add_flag(outer_layers[index], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_clear_flag(outer_layers[index], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_refresh_ext_draw_size(glow->root);
    /* Focus transfer changes position and glow intensity only. Keep the
     * highlight on the left edge so motion cannot flatten the retained
     * left-bright/right-dark outline into a uniformly bright border. */
    lv_obj_set_style_border_side(
        glow->highlight, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_invalidate(glow->root);
    if(glow->selected) {
        if(active) {
            set_selection_halo_opa(glow, glow->profile.max_outer_glow_opa);
            lv_obj_set_style_border_opa(
                glow->highlight, glow->profile.max_highlight_opa, 0);
            return;
        }
        if(glow->reduced_motion) {
            set_selection_halo_opa(
                glow, glow->profile.reduced_motion_outer_glow_opa);
            lv_obj_set_style_border_opa(
                glow->highlight,
                glow->profile.reduced_motion_highlight_opa,
                0);
            return;
        }
        uint16_t linear = sv_dashboard_motion_periodic_triangle_q16(
            glow->motion_elapsed_ms, glow->profile.period_ms);
        uint16_t eased = sv_dashboard_motion_ease_q16(
            SV_DASHBOARD_MOTION_EASE_IN_OUT, linear);
        apply_selection_phase(glow, (uint8_t)(eased >> 8U));
    }
}

void sv_dashboard_lvgl_selection_glow_step(
    sv_dashboard_lvgl_selection_glow_t *glow,
    uint32_t now_ms,
    bool periodic_enabled)
{
    if(glow == NULL || !glow->selected || glow->reduced_motion ||
       glow->profile.period_ms == 0U ||
       (glow->profile.min_outer_glow_opa ==
            glow->profile.max_outer_glow_opa &&
        glow->profile.min_highlight_opa ==
            glow->profile.max_highlight_opa)) return;
    if(glow->transfer_active) {
        glow->motion_last_ms = now_ms;
        glow->motion_clock_initialized = true;
        return;
    }
    if(!glow->motion_clock_initialized) {
        glow->motion_last_ms = now_ms;
        glow->motion_clock_initialized = true;
    }
    uint32_t delta = now_ms - glow->motion_last_ms;
    glow->motion_last_ms = now_ms;
    if(!periodic_enabled) {
        set_selection_halo_opa(
            glow, glow->profile.reduced_motion_outer_glow_opa);
        lv_obj_set_style_border_opa(
            glow->highlight,
            glow->profile.reduced_motion_highlight_opa,
            0);
        return;
    }
    glow->motion_elapsed_ms += delta;
    uint16_t linear = sv_dashboard_motion_periodic_triangle_q16(
        glow->motion_elapsed_ms, glow->profile.period_ms);
    uint16_t eased = sv_dashboard_motion_ease_q16(
        SV_DASHBOARD_MOTION_EASE_IN_OUT, linear);
    apply_selection_phase(glow, (uint8_t)(eased >> 8U));
}

bool sv_dashboard_lvgl_selection_glow_is_active(
    const sv_dashboard_lvgl_selection_glow_t *glow)
{
    return glow != NULL && glow->selected && !glow->reduced_motion &&
           !glow->transfer_active && glow->profile.period_ms != 0U &&
           (glow->profile.min_outer_glow_opa !=
                glow->profile.max_outer_glow_opa ||
            glow->profile.min_highlight_opa !=
                glow->profile.max_highlight_opa);
}
