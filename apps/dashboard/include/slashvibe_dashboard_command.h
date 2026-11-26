#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "large_dashboard.h"
#include "slashvibe_app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_dashboard_command_emit_cb_t)(const char *line, void *user_ctx);
typedef void (*slashvibe_dashboard_command_page_set_cb_t)(large_dashboard_page_t page,
                                                         void *user_ctx);
typedef large_dashboard_page_t (*slashvibe_dashboard_command_page_get_cb_t)(void *user_ctx);
typedef const char *(*slashvibe_dashboard_command_page_name_cb_t)(large_dashboard_page_t page,
                                                                  void *user_ctx);
typedef void (*slashvibe_dashboard_command_simple_cb_t)(void *user_ctx);
typedef void (*slashvibe_dashboard_command_focus_set_cb_t)(uint8_t index, void *user_ctx);
typedef uint8_t (*slashvibe_dashboard_command_u8_get_cb_t)(void *user_ctx);
typedef const sv_host_task_t *(*slashvibe_dashboard_command_task_get_cb_t)(uint8_t index,
                                                                          void *user_ctx);
typedef void (*slashvibe_dashboard_command_scroll_by_cb_t)(int32_t delta_y, void *user_ctx);
typedef int32_t (*slashvibe_dashboard_command_i32_get_cb_t)(void *user_ctx);
typedef bool (*slashvibe_dashboard_command_detail_interaction_get_cb_t)(
    sv_detail_interaction_t *out_interaction,
    void *user_ctx);
typedef bool (*slashvibe_dashboard_command_detail_history_get_cb_t)(
    uint8_t *out_count,
    int8_t *out_active_index,
    void *user_ctx);
typedef struct {
    slashvibe_dashboard_command_emit_cb_t emit;
} slashvibe_dashboard_command_io_t;

typedef struct {
    slashvibe_dashboard_command_page_set_cb_t set_page;
    slashvibe_dashboard_command_page_get_cb_t get_page;
    slashvibe_dashboard_command_page_name_cb_t page_name;
    slashvibe_dashboard_command_simple_cb_t next_page;
    slashvibe_dashboard_command_simple_cb_t prev_page;
    slashvibe_dashboard_command_simple_cb_t focus_next;
    slashvibe_dashboard_command_simple_cb_t focus_prev;
    slashvibe_dashboard_command_focus_set_cb_t focus_set;
    slashvibe_dashboard_command_u8_get_cb_t get_focus;
    slashvibe_dashboard_command_u8_get_cb_t get_count;
    slashvibe_dashboard_command_task_get_cb_t get_task;
    slashvibe_dashboard_command_simple_cb_t open_detail;
    slashvibe_dashboard_command_scroll_by_cb_t scroll_by;
    slashvibe_dashboard_command_simple_cb_t scroll_to_top;
    slashvibe_dashboard_command_simple_cb_t scroll_to_bottom;
    slashvibe_dashboard_command_i32_get_cb_t get_scroll_y;
    slashvibe_dashboard_command_detail_interaction_get_cb_t
        get_detail_interaction;
    slashvibe_dashboard_command_detail_history_get_cb_t get_detail_history;
} slashvibe_dashboard_command_ops_t;

esp_err_t slashvibe_dashboard_command_handle(const char *arg,
                                             const slashvibe_dashboard_command_io_t *io,
                                             const slashvibe_dashboard_command_ops_t *ops,
                                             void *user_ctx);

#ifdef __cplusplus
}
#endif
