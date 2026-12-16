#include "slashvibe_dashboard_lvgl_detail_presentation.h"
#include "slashvibe_detail_interaction.h"

static const char *first_nonempty(const char *first,
                                  const char *second,
                                  const char *third,
                                  const char *fallback)
{
    if(first != NULL && first[0] != '\0') return first;
    if(second != NULL && second[0] != '\0') return second;
    if(third != NULL && third[0] != '\0') return third;
    return fallback;
}

bool sv_dashboard_lvgl_detail_waiting_visible(const sv_host_task_t *task)
{
    return sv_detail_waiting_has_options(task);
}

bool sv_dashboard_lvgl_detail_present(
    const sv_host_task_t *task,
    sv_dashboard_lvgl_detail_presentation_t *out)
{
    if(task == NULL || out == NULL) return false;

    switch(task->state) {
    case SV_HOST_TASK_RUN:
        out->current_step = task->progress_text[0] != '\0' ?
            task->progress_text : "Working";
        out->body = first_nonempty(task->reply_text,
                                   task->progress_text,
                                   task->prompt_text,
                                   "Live task details are projected by SlashVibe Mac.");
        break;
    case SV_HOST_TASK_CHECK:
    case SV_HOST_TASK_IDLE:
        out->current_step = task->prompt_text[0] != '\0' ?
            task->prompt_text : "Result ready";
        out->body = first_nonempty(task->reply_text,
                                   task->progress_text,
                                   task->prompt_text,
                                   "Live task details are projected by SlashVibe Mac.");
        break;
    case SV_HOST_TASK_INPUT:
    case SV_HOST_TASK_APPROVE:
        out->current_step = "Action required";
        out->body = first_nonempty(task->progress_text,
                                   task->reply_text,
                                   task->prompt_text,
                                   "Live task details are projected by SlashVibe Mac.");
        break;
    case SV_HOST_TASK_ERROR:
        out->current_step = "Issue reported";
        out->body = first_nonempty(task->progress_text,
                                   task->reply_text,
                                   task->prompt_text,
                                   "Live task details are projected by SlashVibe Mac.");
        break;
    case SV_HOST_TASK_UNKNOWN:
    default:
        out->current_step = "State unavailable";
        out->body = first_nonempty(
            task->progress_text,
            task->reply_text,
            task->prompt_text,
            "SlashVibe Mac has not provided a reliable state for this task.");
        break;
    }
    return true;
}
