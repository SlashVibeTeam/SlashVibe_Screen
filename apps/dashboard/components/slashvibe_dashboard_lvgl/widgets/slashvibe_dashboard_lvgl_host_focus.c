#include "slashvibe_dashboard_lvgl_host_focus.h"

#include <stddef.h>
#include <string.h>

#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"
#include "../motion/slashvibe_dashboard_lvgl_motion_catalog.h"

typedef struct {
    uint8_t x;
    uint16_t y;
    uint8_t width;
    bool user;
} host_focus_line_t;

/* Demo outline from the approved Host focus hint prototype, relative to the
 * outline origin. User turns are short right-aligned lines; replies are longer
 * left-aligned paragraphs. */
static const host_focus_line_t k_lines[] = {
    {66, 0, 42, true},    {58, 8, 50, true},    {0, 26, 80, false},
    {0, 34, 104, false},  {0, 42, 51, false},   {59, 60, 49, true},
    {0, 78, 79, false},   {0, 86, 107, false},  {0, 94, 94, false},
    {0, 102, 84, false},  {0, 110, 79, false},  {0, 118, 80, false},
    {0, 126, 47, false},  {68, 144, 40, true},  {63, 152, 45, true},
    {0, 170, 95, false},  {0, 178, 91, false},  {0, 186, 35, false},
    {63, 204, 45, true},  {0, 222, 108, false}, {0, 230, 79, false},
    {0, 238, 96, false},  {0, 246, 96, false},  {0, 254, 90, false},
    {0, 262, 79, false},  {0, 270, 41, false},  {53, 288, 55, true},
    {0, 306, 87, false},  {0, 314, 91, false},  {0, 322, 82, false},
    {0, 330, 51, false},  {52, 348, 56, true},  {0, 366, 95, false},
};

enum {
    /* Phase split of the approved motion: shrink to the frame row, then
     * grow into the frame. Exit reverses with its own split. */
    ENTER_SPLIT_Q16 = (45 * 65535) / 100,
    EXIT_SPLIT_Q16 = (55 * 65535) / 100,
    ENTER_DIM_DELAY_MS = 40,
    ENTER_DIM_MS = 200,
    MORPH_BORDER_W = 2,
    MORPH_SOLID_MAX_W = 10,
    MORPH_OUTLINE_MIN_W = 30,
};

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return object;
}

static bool create_lines(lv_obj_t *parent, bool bright)
{
    for(size_t i = 0U; i < sizeof(k_lines) / sizeof(k_lines[0]); ++i) {
        lv_obj_t *line = plain_object(parent);
        if(line == NULL) return false;
        const host_focus_line_t *spec = &k_lines[i];
        uint32_t rgb = spec->user ?
            (bright ? SV_DASHBOARD_LVGL_COLOR_TEXT : SV_DASHBOARD_LVGL_COLOR_TEXT_TERTIARY) :
            (bright ? SV_DASHBOARD_LVGL_COLOR_TEXT_SECONDARY :
                      SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE);
        lv_obj_set_pos(line, spec->x, spec->y);
        lv_obj_set_size(line, spec->width, SV_DASHBOARD_LVGL_HOST_FOCUS_LINE_H);
        lv_obj_set_style_radius(line, SV_DASHBOARD_LVGL_HOST_FOCUS_LINE_RADIUS, 0);
        lv_obj_set_style_bg_color(line, lv_color_hex(rgb), 0);
        lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    }
    return true;
}

/* Children of an outline container are created in k_lines order. */
static void offset_lines(lv_obj_t *container, int32_t offset)
{
    const uint32_t count = lv_obj_get_child_count(container);
    for(uint32_t i = 0U; i < count && i < sizeof(k_lines) / sizeof(k_lines[0]); ++i) {
        const int32_t y = ((int32_t)k_lines[i].y + offset) %
            SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_PERIOD;
        lv_obj_set_y(lv_obj_get_child(container, (int32_t)i), y);
    }
}

static void set_hidden(lv_obj_t *object, bool hidden)
{
    if(object == NULL || lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if(hidden) lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static sv_dashboard_lvgl_host_focus_rect_t frame_rect(
    const sv_dashboard_lvgl_host_focus_t *focus)
{
    return (sv_dashboard_lvgl_host_focus_rect_t) {
        .x = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_X,
        .y = focus->frame_y,
        .width = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_W,
        .height = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_H,
    };
}

/* The thumb after it has shrunk to the frame row, before growing left. */
static sv_dashboard_lvgl_host_focus_rect_t thumb_rect(
    const sv_dashboard_lvgl_host_focus_t *focus)
{
    return (sv_dashboard_lvgl_host_focus_rect_t) {
        .x = focus->origin.x,
        .y = focus->frame_y,
        .width = focus->origin.width,
        .height = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_H,
    };
}

static sv_dashboard_lvgl_host_focus_rect_t lerp_rect(
    sv_dashboard_lvgl_host_focus_rect_t from,
    sv_dashboard_lvgl_host_focus_rect_t to,
    uint16_t progress_q16)
{
    /* Interpolate the right edge so the frame grows leftwards from the
     * screen edge, as the scrollbar it replaces. */
    int32_t from_right = from.x + from.width;
    int32_t to_right = to.x + to.width;
    int32_t right = sv_dashboard_motion_lerp(from_right, to_right, progress_q16);
    int32_t width = sv_dashboard_motion_lerp(from.width, to.width, progress_q16);
    return (sv_dashboard_lvgl_host_focus_rect_t) {
        .x = right - width,
        .y = sv_dashboard_motion_lerp(from.y, to.y, progress_q16),
        .width = width,
        .height = sv_dashboard_motion_lerp(from.height, to.height, progress_q16),
    };
}

static uint16_t segment_q16(uint16_t progress_q16, uint16_t from_q16, uint16_t to_q16)
{
    if(progress_q16 <= from_q16) return 0U;
    if(progress_q16 >= to_q16 || to_q16 <= from_q16) return 65535U;
    return (uint16_t)(((uint32_t)(progress_q16 - from_q16) * 65535U) /
                      (uint32_t)(to_q16 - from_q16));
}

static uint16_t eased(uint16_t progress_q16)
{
    return sv_dashboard_motion_ease_q16(SV_DASHBOARD_MOTION_EASE_OUT, progress_q16);
}

static void place_lens(sv_dashboard_lvgl_host_focus_t *focus,
                       const sv_dashboard_lvgl_host_focus_rect_t *rect,
                       lv_opa_t opa)
{
    lv_obj_set_pos(focus->lens, rect->x, rect->y);
    lv_obj_set_size(focus->lens, rect->width, rect->height);
    lv_obj_set_pos(focus->lens_lines,
                   SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_X - rect->x,
                   SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_Y - rect->y);
    lv_obj_set_style_opa(focus->lens, opa, 0);
    set_hidden(focus->lens, opa == LV_OPA_TRANSP);
}

static void place_morph(sv_dashboard_lvgl_host_focus_t *focus,
                        const sv_dashboard_lvgl_host_focus_rect_t *rect)
{
    lv_obj_set_pos(focus->morph, rect->x, rect->y);
    lv_obj_set_size(focus->morph, rect->width, rect->height);
    int32_t radius = rect->width / 2;
    if(radius > SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_RADIUS) {
        radius = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_RADIUS;
    }
    lv_obj_set_style_radius(focus->morph, radius, 0);
    /* A narrow morph reads as the solid scrollbar thumb; a wide one is an
     * outline over the lens. */
    int32_t fill = rect->width <= MORPH_SOLID_MAX_W ? LV_OPA_COVER :
        rect->width >= MORPH_OUTLINE_MIN_W ? LV_OPA_TRANSP :
        (LV_OPA_COVER * (MORPH_OUTLINE_MIN_W - rect->width)) /
            (MORPH_OUTLINE_MIN_W - MORPH_SOLID_MAX_W);
    lv_obj_set_style_bg_opa(focus->morph, (lv_opa_t)fill, 0);
    set_hidden(focus->morph, false);
}

static void set_outline_opa(sv_dashboard_lvgl_host_focus_t *focus, lv_opa_t opa)
{
    lv_obj_set_style_opa(focus->lines, opa, 0);
    lv_obj_set_style_bg_opa(focus->mask, opa, 0);
    set_hidden(focus->lines, opa == LV_OPA_TRANSP);
    set_hidden(focus->mask, opa == LV_OPA_TRANSP);
}

static void present_settled(sv_dashboard_lvgl_host_focus_t *focus)
{
    const bool shown = focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN;
    set_hidden(focus->morph, true);
    set_outline_opa(focus, shown ? LV_OPA_COVER : LV_OPA_TRANSP);
    sv_dashboard_lvgl_host_focus_rect_t rect = frame_rect(focus);
    place_lens(focus, &rect, shown ? LV_OPA_COVER : LV_OPA_TRANSP);
    lv_obj_set_pos(focus->frame.root, rect.x, rect.y);
    sv_dashboard_lvgl_selection_glow_set_selected(&focus->frame, shown);
    focus->dim_q16 = shown ? 65535U : 0U;
}

static void bring_to_front(sv_dashboard_lvgl_host_focus_t *focus)
{
    lv_obj_t *layers[] = {focus->mask, focus->lines, focus->lens,
                          focus->frame.root, focus->morph};
    for(size_t i = 0U; i < sizeof(layers) / sizeof(layers[0]); ++i) {
        lv_obj_move_foreground(layers[i]);
    }
}

bool sv_dashboard_lvgl_host_focus_create(
    sv_dashboard_lvgl_host_focus_t *focus,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_selection_glow_profile_t *glow_profile,
    bool reduced_motion)
{
    if(focus == NULL || parent == NULL) return false;
    memset(focus, 0, sizeof(*focus));
    focus->reduced_motion = reduced_motion;
    focus->color = lv_color_hex(SV_DASHBOARD_LVGL_COLOR_WAITING);
    focus->frame_y = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TOP_Y +
                     SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TRAVEL;

    focus->mask = plain_object(parent);
    if(focus->mask == NULL) return false;
    lv_obj_set_pos(focus->mask, SV_DASHBOARD_LVGL_HOST_FOCUS_MASK_X,
                   SV_DASHBOARD_LVGL_HEADER_H);
    lv_obj_set_size(focus->mask,
                    SV_DASHBOARD_LVGL_SCREEN_W - SV_DASHBOARD_LVGL_HOST_FOCUS_MASK_X,
                    SV_DASHBOARD_LVGL_SCREEN_H - SV_DASHBOARD_LVGL_HEADER_H);
    lv_obj_set_style_bg_color(focus->mask, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);

    focus->lines = plain_object(parent);
    if(focus->lines == NULL) return false;
    lv_obj_set_pos(focus->lines, SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_X,
                   SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_Y);
    lv_obj_set_size(focus->lines, SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_W,
                    SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_H);
    if(!create_lines(focus->lines, false)) return false;

    /* The lens shows the brightened outline inside the frame. */
    focus->lens = plain_object(parent);
    if(focus->lens == NULL) return false;
    lv_obj_set_style_bg_color(focus->lens, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(focus->lens, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(focus->lens, SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_RADIUS, 0);
    lv_obj_set_style_clip_corner(focus->lens, true, 0);
    focus->lens_lines = plain_object(focus->lens);
    if(focus->lens_lines == NULL) return false;
    lv_obj_set_size(focus->lens_lines, SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_W,
                    SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_H);
    if(!create_lines(focus->lens_lines, true)) return false;

    if(!sv_dashboard_lvgl_selection_glow_create(
           &focus->frame, parent, SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_X, focus->frame_y,
           SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_W, SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_H,
           SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_RADIUS)) return false;
    sv_dashboard_lvgl_selection_glow_configure_motion(&focus->frame, glow_profile,
                                                      reduced_motion);

    /* Growing outline used only while entering or exiting. */
    focus->morph = plain_object(parent);
    if(focus->morph == NULL) return false;
    lv_obj_set_style_border_width(focus->morph, MORPH_BORDER_W, 0);
    lv_obj_set_style_border_opa(focus->morph, LV_OPA_COVER, 0);

    sv_dashboard_lvgl_host_focus_set_color(focus, focus->color);
    present_settled(focus);
    return true;
}

void sv_dashboard_lvgl_host_focus_set_color(
    sv_dashboard_lvgl_host_focus_t *focus,
    lv_color_t color)
{
    if(focus == NULL || focus->morph == NULL) return;
    focus->color = color;
    sv_dashboard_lvgl_selection_glow_set_color(&focus->frame, color);
    lv_obj_set_style_bg_color(focus->morph, color, 0);
    lv_obj_set_style_border_color(focus->morph, color, 0);
}

static void apply_position(sv_dashboard_lvgl_host_focus_t *focus,
                           int32_t y_px,
                           int32_t scroll_px)
{
    if(y_px < 0) y_px = 0;
    if(y_px > SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TRAVEL) {
        y_px = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TRAVEL;
    }
    if(scroll_px < 0) scroll_px = 0;
    const int32_t offset = scroll_px % SV_DASHBOARD_LVGL_HOST_FOCUS_LINES_PERIOD;
    if(offset != focus->lines_offset) {
        focus->lines_offset = offset;
        offset_lines(focus->lines, offset);
        offset_lines(focus->lens_lines, offset);
    }
    const int32_t y = SV_DASHBOARD_LVGL_HOST_FOCUS_FRAME_TOP_Y + y_px;
    if(y == focus->frame_y) return;
    focus->frame_y = y;
    if(focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN) {
        sv_dashboard_lvgl_host_focus_rect_t rect = frame_rect(focus);
        place_lens(focus, &rect, LV_OPA_COVER);
        lv_obj_set_pos(focus->frame.root, rect.x, rect.y);
    }
}

void sv_dashboard_lvgl_host_focus_set_position(
    sv_dashboard_lvgl_host_focus_t *focus,
    int32_t y_px,
    int32_t scroll_px)
{
    if(focus == NULL || focus->lens == NULL) return;
    apply_position(focus, y_px, scroll_px);
}

void sv_dashboard_lvgl_host_focus_set_active(
    sv_dashboard_lvgl_host_focus_t *focus,
    bool active,
    const sv_dashboard_lvgl_host_focus_rect_t *origin,
    uint32_t now_ms)
{
    if(focus == NULL || focus->lens == NULL) return;
    if(active == sv_dashboard_lvgl_host_focus_is_active(focus)) return;
    if(origin != NULL && origin->width > 0 && origin->height > 0) {
        focus->origin = *origin;
    } else if(focus->origin.width <= 0) {
        focus->origin = frame_rect(focus);
    }
    focus->phase = active ? SV_DASHBOARD_LVGL_HOST_FOCUS_ENTERING :
                            SV_DASHBOARD_LVGL_HOST_FOCUS_EXITING;
    focus->started_ms = now_ms;
    sv_dashboard_lvgl_selection_glow_set_selected(&focus->frame, false);
    bring_to_front(focus);
    if(focus->reduced_motion) {
        focus->phase = active ? SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN :
                                SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN;
        present_settled(focus);
        return;
    }
    (void)sv_dashboard_lvgl_host_focus_step(focus, now_ms);
}

bool sv_dashboard_lvgl_host_focus_step(
    sv_dashboard_lvgl_host_focus_t *focus,
    uint32_t now_ms)
{
    if(focus == NULL || !sv_dashboard_lvgl_host_focus_is_animating(focus)) return false;
    const bool entering = focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_ENTERING;
    const uint32_t duration = entering ? SV_DASHBOARD_MOTION_HOST_FOCUS_ENTER_MS :
                                         SV_DASHBOARD_MOTION_HOST_FOCUS_EXIT_MS;
    uint32_t elapsed = now_ms - focus->started_ms;
    if((int32_t)elapsed < 0) elapsed = 0U;
    if(elapsed >= duration) {
        focus->phase = entering ? SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN :
                                  SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN;
        present_settled(focus);
        return false;
    }
    const uint16_t t = (uint16_t)(((uint64_t)elapsed * 65535U) / duration);
    const sv_dashboard_lvgl_host_focus_rect_t frame = frame_rect(focus);
    const sv_dashboard_lvgl_host_focus_rect_t thumb = thumb_rect(focus);
    sv_dashboard_lvgl_host_focus_rect_t rect;
    lv_opa_t outline_opa, lens_opa;
    if(entering) {
        rect = t < ENTER_SPLIT_Q16 ?
            lerp_rect(focus->origin, thumb, eased(segment_q16(t, 0U, ENTER_SPLIT_Q16))) :
            lerp_rect(thumb, frame, eased(segment_q16(t, ENTER_SPLIT_Q16, 65535U)));
        uint16_t reveal = eased(segment_q16(t, ENTER_SPLIT_Q16, 65535U));
        outline_opa = (lv_opa_t)sv_dashboard_motion_lerp(LV_OPA_TRANSP, LV_OPA_COVER, reveal);
        lens_opa = outline_opa;
        uint32_t dim_elapsed = elapsed > ENTER_DIM_DELAY_MS ? elapsed - ENTER_DIM_DELAY_MS : 0U;
        if(dim_elapsed > ENTER_DIM_MS) dim_elapsed = ENTER_DIM_MS;
        focus->dim_q16 = eased((uint16_t)((dim_elapsed * 65535U) / ENTER_DIM_MS));
    } else {
        rect = t < EXIT_SPLIT_Q16 ?
            lerp_rect(frame, thumb, eased(segment_q16(t, 0U, EXIT_SPLIT_Q16))) :
            lerp_rect(thumb, focus->origin, eased(segment_q16(t, EXIT_SPLIT_Q16, 65535U)));
        outline_opa = (lv_opa_t)sv_dashboard_motion_lerp(
            LV_OPA_COVER, LV_OPA_TRANSP, eased(segment_q16(t, 0U, ENTER_SPLIT_Q16)));
        lens_opa = (lv_opa_t)sv_dashboard_motion_lerp(
            LV_OPA_COVER, LV_OPA_TRANSP, eased(segment_q16(t, 0U, EXIT_SPLIT_Q16)));
        focus->dim_q16 = (uint16_t)(65535U - eased(t));
    }
    set_outline_opa(focus, outline_opa);
    place_lens(focus, &rect, lens_opa);
    place_morph(focus, &rect);
    return true;
}

void sv_dashboard_lvgl_host_focus_settle(sv_dashboard_lvgl_host_focus_t *focus)
{
    if(focus == NULL || !sv_dashboard_lvgl_host_focus_is_animating(focus)) return;
    focus->phase = focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_ENTERING ?
        SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN : SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN;
    present_settled(focus);
}

void sv_dashboard_lvgl_host_focus_reset(sv_dashboard_lvgl_host_focus_t *focus)
{
    if(focus == NULL || focus->lens == NULL) return;
    focus->phase = SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN;
    present_settled(focus);
}

bool sv_dashboard_lvgl_host_focus_is_active(
    const sv_dashboard_lvgl_host_focus_t *focus)
{
    return focus != NULL &&
        (focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_ENTERING ||
         focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_SHOWN);
}

bool sv_dashboard_lvgl_host_focus_is_visible(
    const sv_dashboard_lvgl_host_focus_t *focus)
{
    return focus != NULL && focus->phase != SV_DASHBOARD_LVGL_HOST_FOCUS_HIDDEN;
}

bool sv_dashboard_lvgl_host_focus_is_animating(
    const sv_dashboard_lvgl_host_focus_t *focus)
{
    return focus != NULL &&
        (focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_ENTERING ||
         focus->phase == SV_DASHBOARD_LVGL_HOST_FOCUS_EXITING);
}

uint16_t sv_dashboard_lvgl_host_focus_dim_q16(
    const sv_dashboard_lvgl_host_focus_t *focus)
{
    return focus != NULL ? focus->dim_q16 : 0U;
}
