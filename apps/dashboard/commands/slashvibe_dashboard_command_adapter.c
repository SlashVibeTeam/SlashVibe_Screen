#include "slashvibe_dashboard_command_adapter.h"

#include "slashvibe_dashboard_command_adapter_detail_callbacks.h"
#include "slashvibe_dashboard_command_adapter_focus_callbacks.h"
#include "slashvibe_dashboard_command_adapter_page_callbacks.h"
#include "slashvibe_dashboard_command_adapter_scroll_callbacks.h"

static const sv_host_task_t *get_task(uint8_t index, void *user_ctx)
{
    (void)user_ctx;
    return large_dashboard_get_task(index);
}

const slashvibe_dashboard_command_ops_t slashvibe_large_dashboard_command_ops = {
    .set_page = slashvibe_dashboard_command_adapter_set_page,
    .get_page = slashvibe_dashboard_command_adapter_get_page,
    .page_name = slashvibe_dashboard_command_adapter_page_name,
    .next_page = slashvibe_dashboard_command_adapter_next_page,
    .prev_page = slashvibe_dashboard_command_adapter_prev_page,
    .focus_next = slashvibe_dashboard_command_adapter_focus_next,
    .focus_prev = slashvibe_dashboard_command_adapter_focus_prev,
    .focus_set = slashvibe_dashboard_command_adapter_focus_set,
    .get_focus = slashvibe_dashboard_command_adapter_get_focus,
    .get_count = slashvibe_dashboard_command_adapter_get_count,
    .get_task = get_task,
    .open_detail = slashvibe_dashboard_command_adapter_open_detail,
    .scroll_by = slashvibe_dashboard_command_adapter_scroll_by,
    .scroll_to_top = slashvibe_dashboard_command_adapter_scroll_to_top,
    .scroll_to_bottom = slashvibe_dashboard_command_adapter_scroll_to_bottom,
    .get_scroll_y = slashvibe_dashboard_command_adapter_get_scroll_y,
    .get_detail_interaction =
        slashvibe_dashboard_command_adapter_get_detail_interaction,
    .get_detail_history = slashvibe_dashboard_command_adapter_get_detail_history,
};
