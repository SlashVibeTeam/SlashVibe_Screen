#include "slashvibe_dashboard_command_status_line.h"

#include <inttypes.h>
#include <stdio.h>

static const char *detail_surface_name(sv_detail_page_t page)
{
    switch(page) {
    case SV_DETAIL_PAGE_HISTORY:
        return "HISTORY";
    case SV_DETAIL_PAGE_CONTEXT:
        return "CONTEXT";
    case SV_DETAIL_PAGE_MAIN:
    default:
        return "MAIN";
    }
}

static const char *waiting_focus_name(sv_detail_waiting_focus_t focus)
{
    return focus == SV_DETAIL_WAITING_OPTIONS ? "OPTIONS" : "QUESTION";
}

static int32_t detail_scroll_y(const sv_detail_interaction_t *interaction)
{
    switch(interaction->page) {
    case SV_DETAIL_PAGE_HISTORY:
        return interaction->history_scroll_y;
    case SV_DETAIL_PAGE_CONTEXT:
        return interaction->context_scroll_y;
    case SV_DETAIL_PAGE_MAIN:
    default:
        return interaction->main_scroll_y;
    }
}

static int32_t detail_scroll_max(const sv_detail_interaction_t *interaction)
{
    switch(interaction->page) {
    case SV_DETAIL_PAGE_HISTORY:
        return interaction->history_scroll_max;
    case SV_DETAIL_PAGE_CONTEXT:
        return interaction->context_scroll_max;
    case SV_DETAIL_PAGE_MAIN:
    default:
        return interaction->main_scroll_max;
    }
}

void slashvibe_dashboard_command_format_status_line(char *line,
                                                    size_t line_size,
                                                    const char *page_name,
                                                    large_dashboard_page_t page,
                                                    uint8_t focus,
                                                    uint8_t count,
                                                    int32_t scroll_y,
                                                    uint64_t task_id,
                                                    const sv_detail_interaction_t *
                                                        detail_interaction,
                                                    uint8_t history_count,
                                                    int8_t history_active_index)
{
    const char *task_id_text = task_id == 0U ? "-" : NULL;
    char task_id_buffer[24];
    if(task_id_text == NULL) {
        snprintf(task_id_buffer, sizeof(task_id_buffer), "%" PRIu64, task_id);
        task_id_text = task_id_buffer;
    }
    if(page == LARGE_DASHBOARD_PAGE_DETAIL && detail_interaction != NULL) {
        char scroll_fields[192];
        if(detail_interaction->document_enabled) {
            snprintf(scroll_fields,
                     sizeof(scroll_fields),
                     "document_scroll_y=%ld document_main_start=%ld "
                     "document_scroll_max=%ld legacy_surface_scroll_y=%ld "
                     "legacy_surface_scroll_max=%ld",
                     (long)detail_interaction->document_scroll_y,
                     (long)detail_interaction->document_main_start,
                     (long)detail_interaction->document_scroll_max,
                     (long)detail_scroll_y(detail_interaction),
                     (long)detail_scroll_max(detail_interaction));
        } else {
            snprintf(scroll_fields,
                     sizeof(scroll_fields),
                     "detail_scroll_y=%ld detail_scroll_max=%ld",
                     (long)detail_scroll_y(detail_interaction),
                     (long)detail_scroll_max(detail_interaction));
        }
        snprintf(
            line,
            line_size,
            "SVDBG:UI STATUS page=%s(%d) focus=%u count=%u scroll_y=%ld task_id=%s "
            "surface=%s %s "
            "history_count=%u history_active=%d "
            "waiting_focus=%s option=%u/%u",
            page_name,
            (int)page,
            (unsigned)focus,
            (unsigned)count,
            (long)scroll_y,
            task_id_text,
            detail_surface_name(detail_interaction->page),
            scroll_fields,
            (unsigned)history_count,
            (int)history_active_index,
            waiting_focus_name(detail_interaction->waiting_focus),
            (unsigned)detail_interaction->selected_option_index,
            (unsigned)detail_interaction->option_count);
        return;
    }
    if(task_id == 0U) {
        snprintf(line,
                 line_size,
                 "SVDBG:UI STATUS page=%s(%d) focus=%u count=%u scroll_y=%ld task_id=-",
                 page_name,
                 (int)page,
                 (unsigned)focus,
                 (unsigned)count,
                 (long)scroll_y);
        return;
    }
    snprintf(line,
             line_size,
             "SVDBG:UI STATUS page=%s(%d) focus=%u count=%u scroll_y=%ld task_id=%" PRIu64,
             page_name,
             (int)page,
             (unsigned)focus,
             (unsigned)count,
             (long)scroll_y,
             task_id);
}
