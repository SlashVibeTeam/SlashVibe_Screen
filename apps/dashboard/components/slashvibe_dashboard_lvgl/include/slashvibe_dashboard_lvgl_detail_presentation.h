#pragma once

#include <stdbool.h>

#include "slashvibe_app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *current_step;
    const char *body;
} sv_dashboard_lvgl_detail_presentation_t;

bool sv_dashboard_lvgl_detail_present(
    const sv_host_task_t *task,
    sv_dashboard_lvgl_detail_presentation_t *out);
bool sv_dashboard_lvgl_detail_waiting_visible(const sv_host_task_t *task);
const char *sv_dashboard_lvgl_waiting_option_key(
    sv_host_waiting_option_kind_t kind,
    uint8_t index);

#ifdef __cplusplus
}
#endif
