#pragma once

#include <stddef.h>
#include <stdint.h>

#include "large_dashboard.h"

#ifdef __cplusplus
extern "C" {
#endif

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
                                                    int8_t history_active_index);

#ifdef __cplusplus
}
#endif
