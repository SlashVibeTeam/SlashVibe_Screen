#include "slashvibe_dashboard_lvgl_detail_presentation.h"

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

const char *sv_dashboard_lvgl_waiting_option_key(
    sv_host_waiting_option_kind_t kind,
    uint8_t index)
{
    static const char *const keys[] = {"A", "B", "C", "D", "E", "F"};
    if(kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK) return "\xE2\x86\x90";
    return index < (sizeof(keys) / sizeof(keys[0])) ? keys[index] : "?";
}

bool sv_dashboard_lvgl_detail_waiting_visible(const sv_host_task_t *task)
{
    if(task == NULL ||
       (task->state != SV_HOST_TASK_INPUT &&
        task->state != SV_HOST_TASK_APPROVE) ||
       !task->waiting.has_waiting || task->waiting.waiting_id == 0U ||
       task->waiting.question[0] == '\0' ||
       task->waiting.option_count < SV_HOST_MIN_WAITING_OPTIONS ||
       task->waiting.option_count > SV_HOST_MAX_WAITING_ROWS) {
        return false;
    }
    for(uint8_t index = 0U; index < task->waiting.option_count; ++index) {
        const sv_host_waiting_option_t *option = &task->waiting.options[index];
        if(option->option_id == 0U || option->label[0] == '\0') return false;
        for(uint8_t previous = 0U; previous < index; ++previous) {
            if(task->waiting.options[previous].option_id == option->option_id) {
                return false;
            }
        }
    }
    return true;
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
