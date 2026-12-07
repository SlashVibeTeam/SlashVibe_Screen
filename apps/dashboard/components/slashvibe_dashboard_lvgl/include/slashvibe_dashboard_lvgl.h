#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"
#include "markdown_view.h"
#include "slashvibe_dashboard_local_input.h"
#include "slashvibe_dashboard_lvgl_font_catalog.h"
#include "slashvibe_dashboard_lvgl_profiles.h"
#include "slashvibe_dashboard_render_state.h"
#include "slashvibe_diagnostics_projection.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Call on the UI task. Return a static override icon or NULL to use the task provider icon. */
typedef const lv_image_dsc_t *(*sv_dashboard_lvgl_mission_row_logo_cb_t)(
    const sv_host_task_t *task);

typedef struct {
    sv_dashboard_lvgl_font_catalog_t fonts;
    sv_md_fonts_t markdown_fonts;
    bool reduced_motion;
    /* Shared peak-shaving fade-in/fade-out controllers; held by the renderer and executed in the UI tick. */
    bool staggered_page_motion;
    const sv_dashboard_lvgl_status_breathing_profile_t *status_breathing_profile;
    const sv_dashboard_lvgl_selection_glow_profile_t *selection_glow_profile;
    sv_dashboard_local_input_cb_t input_cb;
    void *input_user_data;
    sv_dashboard_lvgl_mission_row_logo_cb_t mission_row_logo;
} sv_dashboard_lvgl_config_t;

typedef struct sv_dashboard_lvgl sv_dashboard_lvgl_t;
size_t sv_dashboard_lvgl_storage_size(void);
size_t sv_dashboard_lvgl_storage_alignment(void);
bool sv_dashboard_lvgl_init(sv_dashboard_lvgl_t **out_renderer,
                            void *storage,
                            size_t storage_size,
                            lv_obj_t *parent,
                            const sv_dashboard_lvgl_config_t *config);
void sv_dashboard_lvgl_deinit(sv_dashboard_lvgl_t **renderer);
void sv_dashboard_lvgl_reset_presentation(sv_dashboard_lvgl_t *renderer);
void sv_dashboard_lvgl_stop_animations(sv_dashboard_lvgl_t *renderer);
void sv_dashboard_lvgl_render(sv_dashboard_lvgl_t *renderer,
                              const sv_dashboard_render_state_t *state,
                              uint32_t now_ms);
void sv_dashboard_lvgl_render_diagnostics(
    sv_dashboard_lvgl_t *renderer,
    const sv_diagnostics_projection_t *presentation,
    uint32_t now_ms);
void sv_dashboard_lvgl_tick(sv_dashboard_lvgl_t *renderer,
                            uint32_t now_ms);
lv_obj_t *sv_dashboard_lvgl_input_target(sv_dashboard_lvgl_t *renderer);
int32_t sv_dashboard_lvgl_list_scroll_y(
    const sv_dashboard_lvgl_t *renderer);
bool sv_dashboard_lvgl_detail_bounds(
    const sv_dashboard_lvgl_t *renderer,
    sv_detail_interaction_bounds_t *bounds);
bool sv_dashboard_lvgl_take_detail_history_rebase(
    sv_dashboard_lvgl_t *renderer,
    int32_t *out_delta_y);
bool sv_dashboard_lvgl_detail_history_active_index(
    const sv_dashboard_lvgl_t *renderer,
    int8_t *out_active_index);
/* Only translations are provided. Content identity switching/host handoff access control; animations on the List/Detail page do not lock the navigation. */
bool sv_dashboard_lvgl_detail_input_blocked(
    const sv_dashboard_lvgl_t *renderer);
bool sv_dashboard_lvgl_handle_key(sv_dashboard_lvgl_t *renderer,
                                  uint32_t key);
void sv_dashboard_lvgl_play_host_handoff(sv_dashboard_lvgl_t *renderer);

#ifdef __cplusplus
}
#endif
