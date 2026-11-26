#pragma once

#include "sv_host_task_record.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A caller-owned copy of the currently published task window. */
#define SV_HOST_TASK_WINDOW_MAX 8U
typedef struct {
    uint64_t task_id;
    sv_host_task_state_t state;
    char title[65];
} sv_host_task_summary_t;

typedef struct {
    uint64_t sequence; /* Host snapshot sequence, scoped to a connection. */
    uint64_t version;  /* Local publication, including changes to the visible window. */
    uint8_t count;
    sv_host_task_summary_t tasks[SV_HOST_TASK_WINDOW_MAX];
} sv_host_task_window_t;

typedef enum {
    SV_HOST_TASKS_OK,
    SV_HOST_TASKS_NO_SNAPSHOT,
    SV_HOST_TASKS_BUSY,
    SV_HOST_TASKS_INVALID_ARGUMENT,
    SV_HOST_TASKS_CHANGED,
    SV_HOST_TASKS_NOT_FOUND,
} sv_host_tasks_result_t;

/* Never waits. Only OK replaces the caller's previous snapshot. */
sv_host_tasks_result_t sv_hostlink_tasks_read_window(sv_host_task_window_t *out);

/* Caller-owned storage; use static or heap storage on the device. */
typedef struct {
    uint64_t sequence;
    uint64_t version;
    uint64_t task_id;
    char prompt[161];
    char progress[129];
    char reply[SV_REPLY_TEXT_MAX + 1U];
    sv_host_waiting_t waiting;
    slashvibe_prompt_history_t history;
    slashvibe_working_items_t working_items;
} sv_host_task_detail_t;

/* Copy the detail of an ID from the same window version. */
sv_host_tasks_result_t sv_hostlink_tasks_read_detail(
    uint64_t version, uint64_t task_id, sv_host_task_detail_t *out);

#ifdef __cplusplus
}
#endif
