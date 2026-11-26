#include "slashvibe_dashboard_lvgl_adapter.h"

#include <string.h>

#include "lvgl.h"
#ifdef SV_DETAIL_MARKDOWN_ENABLE
#include "sv_dashboard_markdown_fonts.h"
#endif
#include "slashvibe_dashboard_lvgl_inspection.h"
#include "slashvibe_ui_theme.h"

static uint32_t default_tick(void *user_data)
{
    (void)user_data;
    return lv_tick_get();
}

static sv_dashboard_lvgl_config_t screen_renderer_config(
    const sv_dashboard_lvgl_adapter_config_t *config)
{
    return (sv_dashboard_lvgl_config_t) {
#ifdef SV_DETAIL_MARKDOWN_ENABLE
        .markdown_fonts = sv_dashboard_markdown_fonts(),
#endif
        .fonts = {
            .provider = SV_UI_FONT_SPACE_GROTESK_MEDIUM_26,
            .provider_value = SV_UI_FONT_SPACE_GROTESK_BOLD_18,
            .provider_badge = SV_UI_FONT_SPACE_GROTESK_BOLD_18,
            .provider_metric = SV_UI_FONT_SPACE_GROTESK_BOLD_24,
            .token_value = SV_UI_FONT_SPACE_GROTESK_MEDIUM_64,
            .token_value_medium = SV_UI_FONT_SPACE_GROTESK_BOLD_52,
            .token_value_small = SV_UI_FONT_SPACE_GROTESK_BOLD_44,
            .status = SV_UI_FONT_SPACE_GROTESK_BOLD_24,
            .title = SV_UI_FONT_MISSION_TITLE,
            .title_selected = SV_UI_FONT_MISSION_TITLE_SELECTED,
            .detail_title = SV_UI_FONT_SPACE_GROTESK_BOLD_32,
            /* Detail header title uses the retained 24px UI scale. */
            .detail_header = SV_UI_FONT_SPACE_GROTESK_MEDIUM_24,
            .detail_status = SV_UI_FONT_SPACE_GROTESK_MEDIUM_28,
            .detail_meta = SV_UI_FONT_GEIST_REGULAR_20,
            .detail_body = SV_UI_FONT_GEIST_REGULAR_24,
            .detail_step = SV_UI_FONT_GEIST_REGULAR_24,
            .detail_current_step = SV_UI_FONT_SPACE_GROTESK_MEDIUM_24,
            /* Geist Light 30 is not approved; Regular 28 is provisional. */
            .detail_output = SV_UI_FONT_GEIST_REGULAR_28,
            .detail_history_meta = SV_UI_FONT_GEIST_REGULAR_24,
            .detail_history_body = SV_UI_FONT_GEIST_REGULAR_28,
        },
        .reduced_motion = config->reduced_motion,
        .staggered_page_motion = true,
        .input_cb = config->input_cb,
        .input_user_data = config->input_user_data,
    };
}

bool sv_dashboard_lvgl_adapter_init(
    sv_dashboard_lvgl_adapter_t *adapter,
    const sv_dashboard_lvgl_adapter_config_t *config)
{
    if(adapter == NULL) {
        return false;
    }

    memset(adapter, 0, sizeof(*adapter));
    if(config == NULL || config->parent == NULL ||
       config->renderer_storage == NULL ||
       config->renderer_storage_size < sv_dashboard_lvgl_storage_size()) {
        return false;
    }

    sv_dashboard_lvgl_config_t renderer_config = screen_renderer_config(config);
    if(!sv_dashboard_lvgl_init(&adapter->renderer,
                               config->renderer_storage,
                               config->renderer_storage_size,
                               config->parent,
                               &renderer_config)) {
        return false;
    }

    adapter->renderer_storage = config->renderer_storage;
    adapter->renderer_storage_size = config->renderer_storage_size;
    adapter->tick_cb = config->tick_cb != NULL ? config->tick_cb : default_tick;
    adapter->tick_user_data = config->tick_user_data;
    adapter->initialized = true;
    return true;
}

void sv_dashboard_lvgl_adapter_deinit(
    sv_dashboard_lvgl_adapter_t *adapter)
{
    if(adapter == NULL) return;
    sv_dashboard_lvgl_deinit(&adapter->renderer);
    adapter->renderer_storage = NULL;
    adapter->renderer_storage_size = 0U;
    adapter->tick_cb = NULL;
    adapter->tick_user_data = NULL;
    adapter->initialized = false;
}

bool sv_dashboard_lvgl_adapter_is_initialized(
    const sv_dashboard_lvgl_adapter_t *adapter)
{
    return adapter != NULL && adapter->initialized;
}

void sv_dashboard_lvgl_adapter_render(
    sv_dashboard_lvgl_adapter_t *adapter,
    const sv_dashboard_render_state_t *render_state)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter) ||
       render_state == NULL) {
        return;
    }
    uint32_t now_ms = adapter->tick_cb != NULL ?
        adapter->tick_cb(adapter->tick_user_data) : default_tick(NULL);
    sv_dashboard_lvgl_render(adapter->renderer, render_state, now_ms);
}

void sv_dashboard_lvgl_adapter_render_diagnostics(
    sv_dashboard_lvgl_adapter_t *adapter,
    const sv_diagnostics_projection_t *presentation)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter) ||
       presentation == NULL) {
        return;
    }
    uint32_t now_ms = adapter->tick_cb != NULL ?
        adapter->tick_cb(adapter->tick_user_data) : default_tick(NULL);
    sv_dashboard_lvgl_render_diagnostics(adapter->renderer,
                                         presentation,
                                         now_ms);
}

void sv_dashboard_lvgl_adapter_tick(
    sv_dashboard_lvgl_adapter_t *adapter,
    uint32_t now_ms)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter)) return;
    sv_dashboard_lvgl_tick(adapter->renderer, now_ms);
}

void sv_dashboard_lvgl_adapter_stop_animations(
    sv_dashboard_lvgl_adapter_t *adapter)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter)) return;
    sv_dashboard_lvgl_stop_animations(adapter->renderer);
}

bool sv_dashboard_lvgl_adapter_inspect(
    const sv_dashboard_lvgl_adapter_t *adapter,
    sv_dashboard_lvgl_adapter_motion_inspection_t *out_inspection)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter) ||
       out_inspection == NULL) {
        return false;
    }
    sv_dashboard_lvgl_inspection_t inspection;
    if(!sv_dashboard_lvgl_inspect(adapter->renderer, &inspection)) {
        return false;
    }
    *out_inspection = (sv_dashboard_lvgl_adapter_motion_inspection_t) {
        .focus_index = inspection.focus_index,
        .selection_y = inspection.selection_frame.y,
        .selection_transfer_active = inspection.selection_transfer_active,
        .focus_progress_q16 = inspection.focus_progress_q16,
        .page_progress_q16 = inspection.page_progress_q16,
        .logical_controller_count = inspection.logical_controller_count,
        .animated_node_count = inspection.animated_node_count,
        .motion_digest = inspection.motion_digest,
    };
    return true;
}

lv_obj_t *sv_dashboard_lvgl_adapter_input_target(
    sv_dashboard_lvgl_adapter_t *adapter)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter)) return NULL;
    return sv_dashboard_lvgl_input_target(adapter->renderer);
}

int32_t sv_dashboard_lvgl_adapter_list_scroll_y(
    const sv_dashboard_lvgl_adapter_t *adapter)
{
    return sv_dashboard_lvgl_adapter_is_initialized(adapter) ?
        sv_dashboard_lvgl_list_scroll_y(adapter->renderer) : 0;
}

bool sv_dashboard_lvgl_adapter_detail_bounds(
    const sv_dashboard_lvgl_adapter_t *adapter,
    sv_detail_interaction_bounds_t *bounds)
{
    return sv_dashboard_lvgl_adapter_is_initialized(adapter) &&
           sv_dashboard_lvgl_detail_bounds(adapter->renderer, bounds);
}

bool sv_dashboard_lvgl_adapter_take_detail_history_rebase(
    sv_dashboard_lvgl_adapter_t *adapter,
    int32_t *out_delta_y)
{
    return sv_dashboard_lvgl_adapter_is_initialized(adapter) &&
           sv_dashboard_lvgl_take_detail_history_rebase(
               adapter->renderer, out_delta_y);
}

bool sv_dashboard_lvgl_adapter_detail_history_active_index(
    const sv_dashboard_lvgl_adapter_t *adapter,
    int8_t *out_active_index)
{
    return sv_dashboard_lvgl_adapter_is_initialized(adapter) &&
           sv_dashboard_lvgl_detail_history_active_index(
               adapter->renderer, out_active_index);
}

bool sv_dashboard_lvgl_adapter_detail_input_blocked(
    const sv_dashboard_lvgl_adapter_t *adapter)
{
    return sv_dashboard_lvgl_adapter_is_initialized(adapter) &&
           sv_dashboard_lvgl_detail_input_blocked(adapter->renderer);
}

void sv_dashboard_lvgl_adapter_play_host_handoff(
    sv_dashboard_lvgl_adapter_t *adapter)
{
    if(!sv_dashboard_lvgl_adapter_is_initialized(adapter)) return;
    sv_dashboard_lvgl_play_host_handoff(adapter->renderer);
}
