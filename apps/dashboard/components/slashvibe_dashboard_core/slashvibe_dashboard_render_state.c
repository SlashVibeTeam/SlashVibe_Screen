#include "slashvibe_dashboard_render_state.h"

#include <stddef.h>
#include <string.h>

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0U) return;
    if(source == NULL) {
        destination[0] = '\0';
        return;
    }
    size_t length = 0U;
    while(length + 1U < capacity && source[length] != '\0') ++length;
    memcpy(destination, source, length);
    destination[length] = '\0';
}

void sv_dashboard_render_state_init(sv_dashboard_render_state_t *render_state)
{
    if(render_state == NULL) return;
    memset(render_state, 0, sizeof(*render_state));
    sv_app_workspace_reset(&render_state->workspace,
                           SV_APP_CONNECTION_DISCONNECTED);
    render_state->page = SV_DASHBOARD_CORE_PAGE_LIST;
    render_state->focus_index = UINT8_MAX;
    render_state->detail_index = UINT8_MAX;
}

void sv_dashboard_render_state_copy_workspace(
    sv_dashboard_render_state_t *render_state,
    const sv_app_workspace_t *workspace,
    uint64_t detail_task_id)
{
    if(render_state == NULL) return;
    if(workspace == NULL) {
        sv_app_workspace_reset(&render_state->workspace,
                               SV_APP_CONNECTION_DISCONNECTED);
        return;
    }
    /* Allow a caller to update the workspace in place. */
    if(workspace != &render_state->workspace) {
        render_state->workspace = *workspace;
    }
    uint8_t count = sv_app_workspace_count(&render_state->workspace);
    for(uint8_t i = 0; i < count; ++i) {
        sv_host_task_t *projected_task = &render_state->workspace.tasks[i];
        const char *source_voice_transcript =
            projected_task->voice_transcript;
        const slashvibe_working_history_t *source_working_history =
            projected_task->working_history;
        const slashvibe_working_history_t *source_prompt_history =
            projected_task->prompt_history;
        const slashvibe_working_items_t *source_working_items =
            projected_task->working_items;
        projected_task->voice_transcript = NULL;
        projected_task->working_history = NULL;
        projected_task->prompt_history = NULL;
        projected_task->working_items = NULL;
        if(detail_task_id == 0U ||
           projected_task->task_id != detail_task_id) {
            continue;
        }
        if(source_voice_transcript != NULL) {
            copy_text(render_state->detail_voice_transcript,
                      sizeof(render_state->detail_voice_transcript),
                      source_voice_transcript);
            projected_task->voice_transcript =
                render_state->detail_voice_transcript;
        }
        const slashvibe_working_history_t *history =
            source_prompt_history != NULL ?
                source_prompt_history : source_working_history;
        if(history != NULL) {
            render_state->detail_working_history = *history;
            if(render_state->detail_working_history.count >
               SLASHVIBE_WORKING_MESSAGE_COUNT_MAX) {
                render_state->detail_working_history.count =
                    SLASHVIBE_WORKING_MESSAGE_COUNT_MAX;
            }
            for(uint8_t j = 0;
                j < render_state->detail_working_history.count; ++j) {
                render_state->detail_working_history
                    .messages[j][SLASHVIBE_WORKING_MESSAGE_TEXT_MAX] = '\0';
            }
        }
        projected_task->working_history =
            source_working_history != NULL ?
                &render_state->detail_working_history : NULL;
        projected_task->prompt_history =
            source_prompt_history != NULL ?
                &render_state->detail_working_history : NULL;
        if(source_working_items != NULL) {
            render_state->detail_working_items = *source_working_items;
            if(render_state->detail_working_items.count >
               SLASHVIBE_WORKING_ITEM_COUNT_MAX) {
                render_state->detail_working_items.count =
                    SLASHVIBE_WORKING_ITEM_COUNT_MAX;
            }
            for(uint8_t j = 0;
                j < render_state->detail_working_items.count; ++j) {
                render_state->detail_working_items.items[j]
                    .text[SLASHVIBE_WORKING_ITEM_TEXT_MAX] = '\0';
            }
            projected_task->working_items =
                &render_state->detail_working_items;
        }
    }
    for(uint8_t i = count; i < SLASHVIBE_APP_MAX_TASKS; ++i) {
        render_state->workspace.tasks[i].voice_transcript = NULL;
        render_state->workspace.tasks[i].working_history = NULL;
        render_state->workspace.tasks[i].prompt_history = NULL;
        render_state->workspace.tasks[i].working_items = NULL;
    }
}
