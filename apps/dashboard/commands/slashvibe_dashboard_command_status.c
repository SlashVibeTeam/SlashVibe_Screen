#include "slashvibe_dashboard_command_status.h"

#include "slashvibe_dashboard_command_output.h"
#include "slashvibe_dashboard_command_status_line.h"

void slashvibe_dashboard_command_print_status(const slashvibe_dashboard_command_io_t *io,
                                              const slashvibe_dashboard_command_ops_t *ops,
                                              void *user_ctx)
{
    large_dashboard_page_t page = ops->get_page(user_ctx);
    uint8_t focus = ops->get_focus(user_ctx);
    uint8_t count = ops->get_count(user_ctx);
    const sv_host_task_t *focused_task =
        focus < count ? ops->get_task(focus, user_ctx) : NULL;
    sv_detail_interaction_t detail_interaction;
    const sv_detail_interaction_t *detail =
        page == LARGE_DASHBOARD_PAGE_DETAIL &&
        ops->get_detail_interaction != NULL &&
        ops->get_detail_interaction(&detail_interaction, user_ctx) ?
        &detail_interaction : NULL;
    uint8_t history_count = 0U;
    int8_t history_active_index = -1;
    if(detail == NULL || detail->page != SV_DETAIL_PAGE_HISTORY ||
       ops->get_detail_history == NULL ||
       !ops->get_detail_history(&history_count,
                                &history_active_index,
                                user_ctx)) {
        history_count = 0U;
        history_active_index = -1;
    }
    char line[320];
    slashvibe_dashboard_command_format_status_line(line,
                                                   sizeof(line),
                                                   ops->page_name(page, user_ctx),
                                                   page,
                                                   focus,
                                                   count,
                                                   ops->get_scroll_y(user_ctx),
                                                   focused_task != NULL ? focused_task->task_id : 0,
                                                   detail,
                                                   history_count,
                                                   history_active_index);
    slashvibe_dashboard_command_emit(io, user_ctx, line);
}
