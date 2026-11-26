#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_dashboard_lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t (*sv_dashboard_lvgl_adapter_tick_cb_t)(void *user_data);

typedef struct {
    lv_obj_t *parent;
    void *renderer_storage;
    size_t renderer_storage_size;
    bool reduced_motion;
    sv_dashboard_lvgl_adapter_tick_cb_t tick_cb;
    void *tick_user_data;
    sv_dashboard_local_input_cb_t input_cb;
    void *input_user_data;
} sv_dashboard_lvgl_adapter_config_t;

typedef struct sv_dashboard_lvgl_adapter {
    sv_dashboard_lvgl_t *renderer;
    void *renderer_storage;
    size_t renderer_storage_size;
    sv_dashboard_lvgl_adapter_tick_cb_t tick_cb;
    void *tick_user_data;
    bool initialized;
} sv_dashboard_lvgl_adapter_t;

typedef struct {
    uint8_t focus_index;
    int32_t selection_y;
    bool selection_transfer_active;
    uint16_t focus_progress_q16;
    uint16_t page_progress_q16;
    uint8_t logical_controller_count;
    uint8_t animated_node_count;
    uint64_t motion_digest;
} sv_dashboard_lvgl_adapter_motion_inspection_t;

/*
 * Compile-only production binding for the shared renderer. It owns only the
 * LVGL presentation object tree; workspace, reducer and RenderState remain
 * owned by the existing dashboard composition.
 */
bool sv_dashboard_lvgl_adapter_init(
    sv_dashboard_lvgl_adapter_t *adapter,
    const sv_dashboard_lvgl_adapter_config_t *config);

void sv_dashboard_lvgl_adapter_deinit(
    sv_dashboard_lvgl_adapter_t *adapter);

bool sv_dashboard_lvgl_adapter_is_initialized(
    const sv_dashboard_lvgl_adapter_t *adapter);

void sv_dashboard_lvgl_adapter_render(
    sv_dashboard_lvgl_adapter_t *adapter,
    const sv_dashboard_render_state_t *render_state);


void sv_dashboard_lvgl_adapter_render_diagnostics(
    sv_dashboard_lvgl_adapter_t *adapter,
    const sv_diagnostics_projection_t *presentation);
void sv_dashboard_lvgl_adapter_tick(
    sv_dashboard_lvgl_adapter_t *adapter,
    uint32_t now_ms);
void sv_dashboard_lvgl_adapter_stop_animations(
    sv_dashboard_lvgl_adapter_t *adapter);
bool sv_dashboard_lvgl_adapter_inspect(
    const sv_dashboard_lvgl_adapter_t *adapter,
    sv_dashboard_lvgl_adapter_motion_inspection_t *out_inspection);

lv_obj_t *sv_dashboard_lvgl_adapter_input_target(
    sv_dashboard_lvgl_adapter_t *adapter);
int32_t sv_dashboard_lvgl_adapter_list_scroll_y(
    const sv_dashboard_lvgl_adapter_t *adapter);
bool sv_dashboard_lvgl_adapter_detail_bounds(
    const sv_dashboard_lvgl_adapter_t *adapter,
    sv_detail_interaction_bounds_t *bounds);
bool sv_dashboard_lvgl_adapter_take_detail_history_rebase(
    sv_dashboard_lvgl_adapter_t *adapter,
    int32_t *out_delta_y);
bool sv_dashboard_lvgl_adapter_detail_history_active_index(
    const sv_dashboard_lvgl_adapter_t *adapter,
    int8_t *out_active_index);
bool sv_dashboard_lvgl_adapter_detail_input_blocked(
    const sv_dashboard_lvgl_adapter_t *adapter);
void sv_dashboard_lvgl_adapter_play_host_handoff(
    sv_dashboard_lvgl_adapter_t *adapter);

#ifdef __cplusplus
}
#endif
