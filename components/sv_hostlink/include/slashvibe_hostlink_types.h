#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "sv_waiting_draft.h"

#include "slashvibe_working_history.h"
#include "slashvibe_reply_limits.h"
#include "slashvibe_task_catalog.h"

#define SLASHVIBE_HOSTLINK_MAX_CARDS 8
#define SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS 2
#define SLASHVIBE_HOSTLINK_MIN_WAITING_OPTIONS 1
#define SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS 6
#define SLASHVIBE_HOSTLINK_DETAIL_CONTEXT_MAX 5
#define SLASHVIBE_HOSTLINK_WORKING_MESSAGE_MAX SLASHVIBE_WORKING_MESSAGE_COUNT_MAX
#define SLASHVIBE_WAITING_QUESTION_MAX 320
#define SLASHVIBE_WAITING_OPTION_LABEL_MAX 128
#define SLASHVIBE_DETAIL_CONTEXT_ITEM_MAX 224
#define SLASHVIBE_WORKING_MESSAGE_MAX SLASHVIBE_WORKING_MESSAGE_TEXT_MAX
#define SLASHVIBE_VOICE_TRANSCRIPT_MAX 1024
#define SLASHVIBE_TOKEN_NAME_MAX 63
#define SLASHVIBE_TOKEN_UNIT_MAX 15
#define SLASHVIBE_TOKEN_SOURCE_MAX 31

typedef enum {
    SLASHVIBE_SNAPSHOT_MODE_UNKNOWN = 0,
    SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD = 1,
    SLASHVIBE_SNAPSHOT_MODE_AUDIO_WAVEFORM = 2,
    SLASHVIBE_SNAPSHOT_MODE_BLANK = 3,
    SLASHVIBE_SNAPSHOT_MODE_BOOTING = 4,
    SLASHVIBE_SNAPSHOT_MODE_ERROR = 5,
    SLASHVIBE_SNAPSHOT_MODE_TOKEN_AUDIT = 6,
    SLASHVIBE_SNAPSHOT_MODE_FAULT = 7,
    SLASHVIBE_SNAPSHOT_MODE_RECOVERY = 8,
    SLASHVIBE_SNAPSHOT_MODE_TASK_DETAIL = 9,
} slashvibe_snapshot_mode_t;

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_PROVIDER_UNKNOWN = 0,
    SLASHVIBE_PROVIDER_CLAUDE_CODE = 1,
    SLASHVIBE_PROVIDER_CODEX_CLI = 2,
    SLASHVIBE_PROVIDER_GEMINI_CLI = 3,
    SLASHVIBE_PROVIDER_CURSOR_AGENT = 4,
    SLASHVIBE_PROVIDER_CODEX_APP = 5,
    SLASHVIBE_PROVIDER_ANTIGRAVITY = 6,
    SLASHVIBE_PROVIDER_CLAUDE = 7,
    SLASHVIBE_PROVIDER_CLINE = 8,
    SLASHVIBE_PROVIDER_CODEBUDDY = 9,
    SLASHVIBE_PROVIDER_DEVIN = 10,
    SLASHVIBE_PROVIDER_DSH = 11,
    SLASHVIBE_PROVIDER_GITHUB_COPILOT = 12,
    SLASHVIBE_PROVIDER_GROK_BOT = 13,
    SLASHVIBE_PROVIDER_HERMES_AGENT = 14,
    SLASHVIBE_PROVIDER_JUNIE = 15,
    SLASHVIBE_PROVIDER_KILO_CODE = 16,
    SLASHVIBE_PROVIDER_KIMI_CODE = 17,
    SLASHVIBE_PROVIDER_KIRO = 18,
    SLASHVIBE_PROVIDER_OPENCLAW = 19,
    SLASHVIBE_PROVIDER_OPENCODE = 20,
    SLASHVIBE_PROVIDER_OPENHANDS = 21,
    SLASHVIBE_PROVIDER_PI_AGENT = 22,
    SLASHVIBE_PROVIDER_QODER = 23,
    SLASHVIBE_PROVIDER_QWEN_CODE = 24,
    SLASHVIBE_PROVIDER_ROO_CODE = 25,
    SLASHVIBE_PROVIDER_TRAE = 26,
    SLASHVIBE_PROVIDER_WINDSURF = 27,
    SLASHVIBE_PROVIDER_GROK_BUILD = 28,
    SLASHVIBE_TASK_PROVIDER_COUNT,
} slashvibe_provider_t;

typedef enum {
    SLASHVIBE_BOARD_IDLE = 0,
    SLASHVIBE_BOARD_RUN = 1,
    SLASHVIBE_BOARD_CHECK = 2,
    SLASHVIBE_BOARD_INPUT = 3,
    SLASHVIBE_BOARD_APPROVE = 4,
    SLASHVIBE_BOARD_ERROR = 5,
} slashvibe_board_state_t;

typedef enum {
    SLASHVIBE_VOICE_PHASE_NONE = 0,
    SLASHVIBE_VOICE_PHASE_LISTENING = 1,
    SLASHVIBE_VOICE_PHASE_RECORDING = 2,
    SLASHVIBE_VOICE_PHASE_TRANSCRIBING = 3,
    SLASHVIBE_VOICE_PHASE_FAILED = 4,
    SLASHVIBE_VOICE_PHASE_TRANSCRIPT_READY = 5,
    SLASHVIBE_VOICE_PHASE_SUBMITTING = 6,
} slashvibe_voice_phase_t;

typedef struct {
    bool present;
    uint64_t target_task_id;
    slashvibe_provider_t provider;
    slashvibe_voice_phase_t phase;
    uint32_t elapsed_seconds;
    uint64_t snapshot_sequence;
    uint32_t last_update_ms;
    char transcript[SLASHVIBE_VOICE_TRANSCRIPT_MAX + 1U];
} slashvibe_voice_overlay_state_t;

typedef enum {
    SLASHVIBE_TOKEN_BILLING_UNKNOWN = 0,
    SLASHVIBE_TOKEN_BILLING_API_COST = 1,
    SLASHVIBE_TOKEN_BILLING_SUBSCRIPTION = 2,
    SLASHVIBE_TOKEN_BILLING_TOKEN_USAGE = 3,
} slashvibe_token_billing_kind_t;

typedef enum {
    SLASHVIBE_TOKEN_HEALTH_UNKNOWN = 0,
    SLASHVIBE_TOKEN_HEALTH_SAFE = 1,
    SLASHVIBE_TOKEN_HEALTH_HOT = 2,
    SLASHVIBE_TOKEN_HEALTH_STALE = 3,
    SLASHVIBE_TOKEN_HEALTH_ERROR = 4,
} slashvibe_token_health_t;

enum {
    SLASHVIBE_TOKEN_EXT_FLAG_EXPANDED = 1U << 0,
    SLASHVIBE_TOKEN_EXT_FLAG_STALE = 1U << 1,
    SLASHVIBE_TOKEN_EXT_FLAG_FALLBACK = 1U << 2,
    SLASHVIBE_TOKEN_EXT_FLAG_LIMITS = 1U << 3,
};

typedef struct {
    bool has_metric;
    uint64_t token_id;
    slashvibe_provider_t provider;
    slashvibe_token_billing_kind_t billing_kind;
    slashvibe_token_health_t health;
    uint8_t flags;
    uint64_t updated_at_ms;
    int64_t collapsed_milli;
    int64_t primary_milli;
    int64_t secondary_milli;
    int64_t daily_limit_milli;
    int64_t monthly_limit_milli;
    uint64_t reset_at_ms;
    uint32_t window_seconds;
    char name[SLASHVIBE_TOKEN_NAME_MAX + 1];
    char unit[SLASHVIBE_TOKEN_UNIT_MAX + 1];
    char source[SLASHVIBE_TOKEN_SOURCE_MAX + 1];
} slashvibe_token_metric_t;

typedef enum {
    SLASHVIBE_WAITING_OPTION_NORMAL = 0,
    SLASHVIBE_WAITING_OPTION_OTHER = 1,
    SLASHVIBE_WAITING_OPTION_NAVIGATION_BACK = 2,
} slashvibe_waiting_option_kind_t;

typedef struct {
    uint64_t option_id;
    slashvibe_waiting_option_kind_t kind;
    char label[SLASHVIBE_WAITING_OPTION_LABEL_MAX + 1];
} slashvibe_waiting_option_t;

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
    char question[SLASHVIBE_WAITING_QUESTION_MAX + 1];
    slashvibe_waiting_option_t options[SLASHVIBE_HOSTLINK_MAX_WAITING_OPTIONS];
} slashvibe_waiting_state_t;

typedef struct {
    bool has_card;
    bool recording_view;
    slashvibe_voice_phase_t voice_phase;
    uint64_t task_id;
    slashvibe_provider_t provider;
    slashvibe_board_state_t board_state;
    uint32_t elapsed_seconds;
    uint64_t snapshot_sequence;
    uint32_t last_update_ms;
    char title[65];
    char progress_text[129];
    char prompt_text[161];
    char reply_text[SV_REPLY_TEXT_MAX + 1U];
    const char *voice_transcript;
    bool semantic_detail_lists;
    const slashvibe_prompt_history_t *prompt_history;
    const slashvibe_working_items_t *working_items;
    uint32_t working_items_hash;
    const slashvibe_working_history_t *working_history;
    uint32_t working_history_hash;
    uint8_t detail_context_item_count;
    char detail_context_items[SLASHVIBE_HOSTLINK_DETAIL_CONTEXT_MAX]
                             [SLASHVIBE_DETAIL_CONTEXT_ITEM_MAX + 1];
    slashvibe_waiting_state_t waiting;
} slashvibe_card_state_t;

typedef struct {
    bool has_cards;
    slashvibe_snapshot_mode_t mode;
    uint8_t count;
    uint8_t selected_index;
    uint64_t snapshot_sequence;
    uint32_t last_update_ms;
    uint16_t token_flags;
    uint8_t token_metric_count;
    uint8_t token_selected_index;
    slashvibe_voice_overlay_state_t voice_overlay;
    slashvibe_token_metric_t token_metrics[SLASHVIBE_HOSTLINK_MAX_TOKEN_METRICS];
    slashvibe_card_state_t cards[SLASHVIBE_HOSTLINK_MAX_CARDS];
    sv_task_catalog_t task_catalog;
} slashvibe_cards_state_t;

/* Maintain a summary of the same version of the query; do not include the main text of the task or internal pointers in storage. */
typedef struct {
    bool has_cards;
    uint8_t count;
    uint8_t selected_index;
    uint64_t snapshot_sequence;
    uint32_t selected_reply_bytes;
} sv_hostlink_task_summary_t;

typedef enum {
    SLASHVIBE_HOSTLINK_DISCONNECTED = 0,
    SLASHVIBE_HOSTLINK_NO_AGENT,
    SLASHVIBE_HOSTLINK_HAS_CARD,
} slashvibe_hostlink_status_t;

typedef struct {
    uint32_t line_count;
    uint32_t report_count;
    uint32_t parse_error_count;
    uint32_t crc_error_count;
    uint32_t invalid_report_count;
    uint32_t ignored_opcode_count;
    uint32_t snapshot_frame_count;
    uint32_t snapshot_invalid_frame_count;
    uint32_t snapshot_too_large_count;
    uint32_t snapshot_complete_count;
    uint32_t snapshot_parse_error_count;
    uint32_t snapshot_lock_count;
    uint32_t snapshot_lock_timeout_count;
    uint32_t snapshot_lock_wait_total_ms;
    uint32_t snapshot_lock_wait_max_ms;
    uint32_t snapshot_lock_hold_total_ms;
    uint32_t snapshot_lock_hold_max_ms;
    uint32_t ui_sync_count;
    uint64_t ui_capture_total_us;
    uint32_t ui_capture_max_us;
    uint64_t ui_apply_total_us;
    uint32_t ui_apply_max_us;
    uint32_t tx_report_count;
    uint32_t tx_error_count;
    uint32_t mc_frame_count;
    uint32_t mc_parse_error_count;
    uint32_t mc_crc_error_count;
    uint32_t physical_input_admission_failure_count;
    uint32_t interaction_drop_count;
    uint32_t joystick_admitted_count;
    uint32_t joystick_rejected_count;
    uint32_t joystick_acked_count;
    uint32_t joystick_fault_count;
    uint8_t joystick_pending_count;
    bool joystick_faulted;
    uint16_t last_report_sequence;
    uint16_t last_mc_sequence;
    uint8_t last_opcode;
    bool protocol_ready;
    bool usb_suspended;
    uint32_t host_sleep_cancelled_input_count;
    bool projection_ready;
    bool pool_stale;
    uint32_t session_generation;
    uint64_t last_snapshot_sequence;
    uint32_t last_rx_ms;
    uint32_t last_mc_rx_ms;
    uint32_t last_snapshot_ms;
    uint32_t last_error_ms;
} slashvibe_hostlink_runtime_stats_t;

const char *slashvibe_provider_name(slashvibe_provider_t provider);
const char *slashvibe_board_state_name(slashvibe_board_state_t state);
const char *slashvibe_hostlink_status_name(slashvibe_hostlink_status_t status);

#ifdef __cplusplus
}
#endif
