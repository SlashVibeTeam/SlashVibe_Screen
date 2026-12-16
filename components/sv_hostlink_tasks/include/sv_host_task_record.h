#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "slashvibe_hostlink_types.h"
#include "sv_waiting_draft.h"
#include "slashvibe_working_history.h"
#include "slashvibe_reply_limits.h"

#define SV_HOST_MIN_WAITING_OPTIONS 1
#define SV_HOST_MAX_WAITING_OPTIONS 6
#define SV_HOST_MAX_WAITING_ROWS (SV_HOST_MAX_WAITING_OPTIONS + 1)
#define SV_HOST_DETAIL_CONTEXT_MAX 5
#define SV_HOST_WAITING_QUESTION_MAX 320
#define SV_HOST_WAITING_OPTION_LABEL_MAX 128
#define SV_HOST_DETAIL_CONTEXT_ITEM_MAX 224
#define SV_HOST_WORKING_MESSAGE_MAX SLASHVIBE_WORKING_MESSAGE_TEXT_MAX

typedef slashvibe_provider_t sv_host_provider_t;

#define SV_HOST_PROVIDER_UNKNOWN SLASHVIBE_PROVIDER_UNKNOWN
#define SV_HOST_PROVIDER_CLAUDE SLASHVIBE_PROVIDER_CLAUDE_CODE
#define SV_HOST_PROVIDER_CODEX SLASHVIBE_PROVIDER_CODEX_CLI
#define SV_HOST_PROVIDER_GEMINI SLASHVIBE_PROVIDER_GEMINI_CLI
#define SV_HOST_PROVIDER_CURSOR SLASHVIBE_PROVIDER_CURSOR_AGENT
#define SV_HOST_PROVIDER_CODEX_APP SLASHVIBE_PROVIDER_CODEX_APP

typedef enum {
    SV_HOST_TASK_IDLE = 0,
    SV_HOST_TASK_RUN,
    SV_HOST_TASK_CHECK,
    SV_HOST_TASK_INPUT,
    SV_HOST_TASK_APPROVE,
    SV_HOST_TASK_ERROR,
    SV_HOST_TASK_UNKNOWN,
} sv_host_task_state_t;

typedef enum {
    SV_HOST_VOICE_NONE = 0,
    SV_HOST_VOICE_LISTENING,
    SV_HOST_VOICE_RECORDING,
    SV_HOST_VOICE_TRANSCRIBING,
    SV_HOST_VOICE_FAILED,
    SV_HOST_VOICE_TRANSCRIPT_READY,
    SV_HOST_VOICE_SUBMITTING,
} sv_host_voice_phase_t;
typedef enum {
    SV_HOST_WAITING_OPTION_NORMAL = 0,
    SV_HOST_WAITING_OPTION_OTHER = 1,
    SV_HOST_WAITING_OPTION_NAVIGATION_BACK = 2,
} sv_host_waiting_option_kind_t;

typedef struct {
    uint64_t option_id;
    sv_host_waiting_option_kind_t kind;
    char label[SV_HOST_WAITING_OPTION_LABEL_MAX + 1];
} sv_host_waiting_option_t;

typedef struct {
    bool has_waiting;
    bool can_open_host_session;
    uint64_t waiting_id;
    uint8_t question_type;
    uint8_t right_action;
    bool can_go_back;
    bool can_skip;
    bool completing_on_mac;
    uint16_t question_index;
    uint16_t question_total; /* Zero when the snapshot omits task field 9. */
    sv_waiting_draft_t draft;
    uint64_t selected_option_id;
    uint8_t option_count;
    char question[SV_HOST_WAITING_QUESTION_MAX + 1];
    sv_host_waiting_option_t options[SV_HOST_MAX_WAITING_ROWS];
} sv_host_waiting_t;

typedef struct {
    bool has_task;
    bool recording_view;
    sv_host_voice_phase_t voice_phase;
    uint64_t task_id;
    sv_host_provider_t provider;
    sv_host_task_state_t state;
    uint32_t elapsed_seconds;
    uint64_t sequence;
    uint32_t last_update_ms;
    char title[96];
    char progress_text[129];
    char prompt_text[161];
    char reply_text[SV_REPLY_TEXT_MAX + 1U];
    const char *voice_transcript;
    bool semantic_detail_lists;
    const slashvibe_prompt_history_t *prompt_history;
    const slashvibe_working_items_t *working_items;
    /* Legacy shared list, used only when semantic_detail_lists is false. */
    const slashvibe_working_history_t *working_history;
    uint8_t detail_context_item_count;
    char detail_context_items[SV_HOST_DETAIL_CONTEXT_MAX]
                             [SV_HOST_DETAIL_CONTEXT_ITEM_MAX + 1];
    sv_host_waiting_t waiting;
} sv_host_task_t;
