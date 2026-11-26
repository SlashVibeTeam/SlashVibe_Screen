#include "slashvibe_dashboard_command_task.h"

#include <stddef.h>
#include <stdio.h>

#include "slashvibe_command_parse.h"
#include "slashvibe_dashboard_command_output.h"

static const char *trim_spaces(const char *text)
{
    while(text != NULL && *text == ' ') {
        text++;
    }
    return text;
}

static void copy_line_field(char *dst, size_t dst_size, const char *src)
{
    if(dst == NULL || dst_size == 0) return;
    if(src == NULL) src = "";

    size_t i = 0;
    for(; i + 1U < dst_size && src[i] != '\0'; ++i) {
        char ch = src[i];
        if(ch == '\r' || ch == '\n' || ch == '"') {
            ch = ' ';
        }
        dst[i] = ch;
    }
    dst[i] = '\0';
}

static esp_err_t handle_list(const slashvibe_dashboard_command_io_t *io,
                             const slashvibe_dashboard_command_ops_t *ops,
                             void *user_ctx)
{
    if(ops == NULL || ops->get_count == NULL || ops->get_focus == NULL ||
       ops->get_task == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t count = ops->get_count(user_ctx);
    uint8_t focus = ops->get_focus(user_ctx);
    char line[320];

    snprintf(line,
             sizeof(line),
             "SVDBG:UI TASK LIST count=%u focus=%u",
             (unsigned)count,
             (unsigned)focus);
    slashvibe_dashboard_command_emit(io, user_ctx, line);

    for(uint8_t i = 0; i < count; ++i) {
        const sv_host_task_t *task = ops->get_task(i, user_ctx);
        if(task == NULL) continue;

        char title[sizeof(task->title)];
        char progress[sizeof(task->progress_text)];
        copy_line_field(title, sizeof(title), task->title);
        copy_line_field(progress, sizeof(progress), task->progress_text);
        int written = snprintf(line, sizeof(line),
                 "SVDBG:UI TASK %u selected=%u provider=\"%s\" state=%s progress=\"%s\" title=\"%s\"",
                 (unsigned)i,
                 i == focus ? 1U : 0U,
                 sv_app_provider_name(task->provider),
                 sv_app_task_state_name(task->state),
                 progress,
                 title);
        if(written < 0 || (size_t)written >= sizeof(line)) return ESP_ERR_INVALID_SIZE;
        slashvibe_dashboard_command_emit(io, user_ctx, line);
    }

    return ESP_OK;
}

/* The snapshot is published by the host. The old debugging commands still distinguish between retired operations and invalid parameters. */
static bool matches_token(const char *value, const char *const tokens[])
{
    for(size_t i = 0; tokens[i] != NULL; ++i) {
        if(slashvibe_command_token_equals(value, tokens[i])) return true;
    }
    return false;
}

static bool is_retired_task_command(const char *value)
{
    static const char *const actions[] = {
        "ADD", "NEW", "REMOVE", "DELETE", "ATTENTION", "NEXT_ATTENTION", NULL,
    };
    static const char *const states[] = {
        "WORKING", "RUN", "ERROR", "WAITING", "INPUT", "READY", "CHECK",
        "IDLE", "UNKNOWN", "APPROVE", NULL,
    };
    static const char *const move_directions[] = {
        "UP", "PREV", "PREVIOUS", "DOWN", "NEXT", NULL,
    };
    static const char *const keys[] = {
        "N", "X", "W", "E", "A", "D", "I", "U", "T", "R",
        "[", "LEFT", "]", "RIGHT", "SPACE", NULL,
    };

    if(matches_token(value, actions)) return true;
    const char *arg;
    if((arg = slashvibe_command_prefixed_value(value, "STATUS ")) != NULL ||
       (arg = slashvibe_command_prefixed_value(value, "STATE ")) != NULL ||
       (arg = slashvibe_command_prefixed_value(value, "SET ")) != NULL ||
       (arg = slashvibe_command_prefixed_value(value, "NEXT ")) != NULL) {
        return matches_token(trim_spaces(arg), states);
    }
    if((arg = slashvibe_command_prefixed_value(value, "MOVE ")) != NULL) {
        int32_t delta = 0;
        arg = trim_spaces(arg);
        return matches_token(arg, move_directions) ||
               (slashvibe_command_parse_i32(arg, &delta) && delta != 0);
    }
    if((arg = slashvibe_command_prefixed_value(value, "KEY ")) != NULL) {
        return matches_token(trim_spaces(arg), keys);
    }
    return false;
}

esp_err_t slashvibe_dashboard_command_handle_task(const char *value,
                                                  const slashvibe_dashboard_command_io_t *io,
                                                  const slashvibe_dashboard_command_ops_t *ops,
                                                  void *user_ctx)
{
    value = trim_spaces(value);
    if(value == NULL || ops == NULL) return ESP_ERR_INVALID_ARG;
    if(slashvibe_command_token_equals(value, "LIST")) {
        return handle_list(io, ops, user_ctx);
    }
    return is_retired_task_command(value) ? ESP_ERR_INVALID_STATE : ESP_ERR_INVALID_ARG;
}
