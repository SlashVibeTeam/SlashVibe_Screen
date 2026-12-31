#include "voice_beam.h"
#include "voice_beam_intro.h"
#include "../slashvibe_dashboard_lvgl_effects.h"
#include "sv_screen_geometry.h"

_Static_assert(VOICE_BEAM_WIDTH >= SV_SCREEN_VISIBLE_W, "the beam must span the screen");

typedef struct {
    voice_beam_model_t model;
    lv_draw_buf_t *buffer;
    uint16_t origin_x;
    lv_opa_t opacity;
    uint8_t first_row;
    sv_dashboard_lvgl_status_glow_t orb;
} beam_t;

static void update_orb(beam_t *b)
{
    voice_beam_intro_frame_t frame = voice_beam_intro_frame(b->model.start_ms);
    if(!frame.orb_opacity) {
        lv_obj_add_flag(b->orb.root, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(b->orb.root, LV_OBJ_FLAG_HIDDEN);
    sv_dashboard_lvgl_status_glow_set_center(&b->orb, b->origin_x,
                                             (frame.orb_y_q8 + 128U) / 256U);
    sv_dashboard_lvgl_status_glow_set_deformation(&b->orb,
        frame.orb_scale_x_q8, frame.orb_scale_y_q8,
        (frame.orb_opacity * (uint32_t)b->opacity) / 255U);
}

static void redraw(lv_obj_t *obj, beam_t *b)
{
    unsigned current_row = voice_beam_model_first_row(&b->model);
    unsigned first_row = current_row < b->first_row ? current_row : b->first_row;
    if(first_row < VOICE_BEAM_HEIGHT) {
        voice_beam_model_render_rows(&b->model, (uint16_t *)b->buffer->data,
                                     b->origin_x, first_row);
        lv_area_t area = {0, (int32_t)first_row, VOICE_BEAM_WIDTH - 1, VOICE_BEAM_HEIGHT - 1};
        lv_draw_buf_flush_cache(b->buffer, &area);
        lv_area_t bounds;
        lv_obj_get_coords(obj, &bounds);
        lv_area_move(&area, bounds.x1, bounds.y1);
        lv_obj_invalidate_area(obj, &area);
    }
    b->first_row = current_row;
    /* LVGL itself invalidates old/new orb bounds as these image transforms move. */
    update_orb(b);
}

static void on_delete(lv_event_t *event)
{
    beam_t *b = lv_event_get_user_data(event);
    lv_draw_buf_destroy(b->buffer);
    lv_free(b);
}

lv_obj_t *voice_beam_create(lv_obj_t *parent)
{
    LV_ASSERT_NULL(parent);
    beam_t *b = lv_malloc_zeroed(sizeof(*b));
    if(!b) return NULL;
    b->buffer = lv_draw_buf_create(VOICE_BEAM_WIDTH, VOICE_BEAM_HEIGHT,
                                  LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
    if(!b->buffer) { lv_free(b); return NULL; }
    /* This rasterizer writes contiguous rows; reject incompatible alignment. */
    if(b->buffer->header.stride != VOICE_BEAM_WIDTH * sizeof(uint16_t)) {
        lv_draw_buf_destroy(b->buffer);
        lv_free(b);
        return NULL;
    }
    voice_beam_model_init(&b->model);
    b->origin_x = 40;
    b->opacity = LV_OPA_COVER;
    lv_obj_t *obj = lv_canvas_create(parent);
    lv_obj_set_user_data(obj, b);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_canvas_set_draw_buf(obj, b->buffer);
    /* Image's content sizing would otherwise grow with the falling child. */
    lv_obj_set_size(obj, SV_SCREEN_VISIBLE_W, VOICE_BEAM_HEIGHT);
    lv_obj_add_event_cb(obj, on_delete, LV_EVENT_DELETE, b);
    /* Same factory, same A8 assets, same halo/core scale and paint order as P4. */
    if(!sv_dashboard_lvgl_status_glow_create_centered(&b->orb, obj, b->origin_x, 35)) {
        lv_obj_delete(obj);
        return NULL;
    }
    sv_dashboard_lvgl_status_glow_set_color(&b->orb, lv_color_hex(0x72FF47));
    voice_beam_tick(obj, 0, 0);
    return obj;
}

void voice_beam_tick(lv_obj_t *obj, uint16_t level, uint32_t dt)
{
    beam_t *b = lv_obj_get_user_data(obj);
    LV_ASSERT_NULL(b);
    voice_beam_model_step(&b->model, level, dt);
    redraw(obj, b);
}

void voice_beam_start(lv_obj_t *obj)
{
    beam_t *b = lv_obj_get_user_data(obj);
    voice_beam_model_start(&b->model);
    voice_beam_tick(obj, 0, 0);
}

void voice_beam_reset(lv_obj_t *obj)
{
    beam_t *b = lv_obj_get_user_data(obj);
    voice_beam_model_reset(&b->model);
    voice_beam_tick(obj, 0, 0);
}

voice_beam_phase_t voice_beam_get_phase(lv_obj_t *obj)
{
    beam_t *b = lv_obj_get_user_data(obj);
    return b->model.phase;
}

void voice_beam_set_origin_x(lv_obj_t *obj, uint16_t origin_x)
{
    LV_ASSERT(origin_x < VOICE_BEAM_WIDTH);
    beam_t *b = lv_obj_get_user_data(obj);
    b->origin_x = origin_x;
    redraw(obj, b);
}

void voice_beam_set_opacity(lv_obj_t *obj, lv_opa_t opacity)
{
    beam_t *b = lv_obj_get_user_data(obj);
    if(b->opacity == opacity) return;
    b->opacity = opacity;
    lv_obj_set_style_image_opa(obj, opacity, 0);
    update_orb(b);
}

void voice_beam_set_colors(lv_obj_t *obj, const voice_beam_rgb_t colors[5],
                           voice_beam_rgb_t voice, voice_beam_rgb_t background)
{
    beam_t *b = lv_obj_get_user_data(obj);
    LV_ASSERT_NULL(b);
    voice_beam_model_set_colors(&b->model, colors, voice, background);
    b->first_row = 0; /* A changed background requires a complete repaint. */
    sv_dashboard_lvgl_status_glow_set_color(&b->orb,
        lv_color_hex(((uint32_t)voice.r << 16) | ((uint32_t)voice.g << 8) | voice.b));
    redraw(obj, b);
}
