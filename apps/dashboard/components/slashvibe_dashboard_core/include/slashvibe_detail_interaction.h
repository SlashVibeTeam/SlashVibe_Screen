#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_DETAIL_SCROLL_STEP = 120,
    SV_DETAIL_CONTEXT_SCROLL_STEP = 240,
    SV_DETAIL_MAX_WAITING_ROWS = SV_HOST_MAX_WAITING_ROWS + 1,
    /* Travel of the on-device Host focus frame while the Mac owns the
     * joystick, in pixels from the top of the conversation outline. The
     * frame slides at this speed for as long as Up or Down is held. */
    SV_DETAIL_HOST_FOCUS_TRAVEL_PX = 316,
    SV_DETAIL_HOST_FOCUS_SPEED_PX_PER_SEC = 240,
};

typedef enum {
    SV_DETAIL_PAGE_MAIN = 0,
    SV_DETAIL_PAGE_HISTORY,
    SV_DETAIL_PAGE_CONTEXT,
} sv_detail_page_t;

typedef enum {
    SV_DETAIL_WAITING_QUESTION = 0,
    SV_DETAIL_WAITING_OPTIONS,
} sv_detail_waiting_focus_t;

typedef enum {
    SV_DETAIL_INPUT_UP = 0,
    SV_DETAIL_INPUT_DOWN,
    SV_DETAIL_INPUT_ENTER,
    SV_DETAIL_INPUT_RIGHT,
    SV_DETAIL_INPUT_SKIP,
} sv_detail_input_t;

/* The relative positions of the options after rendering; callers with count=0 continue to use the fixed option_step. */
typedef struct {
    uint8_t count;
    int32_t offsets[SV_DETAIL_MAX_WAITING_ROWS];
    int32_t read_tail[SV_DETAIL_MAX_WAITING_ROWS];
} sv_detail_waiting_option_layout_t;

typedef struct {
    int32_t main_scroll_max;
    int32_t question_scroll_max;
    int32_t history_scroll_max;
    int32_t context_scroll_max;
    /* Unified Detail document geometry. Older callers leave document_enabled
     * false and keep the legacy surface-local interaction behavior. */
    bool document_enabled;
    int32_t document_scroll_max;
    int32_t document_history_start;
    int32_t document_main_start;
    int32_t document_context_start;
    int32_t document_voice_start;
    int32_t document_waiting_options_start;
    int32_t document_waiting_option_step;
    sv_detail_waiting_option_layout_t document_waiting_options;
    /* The question this geometry belongs to; 0 when no options are rendered.
     * It lags the task while a question transition shows the old content. */
    uint64_t document_waiting_id;
    /* Smallest scroll position that shows the whole first option. */
    int32_t document_waiting_first_visible_y;
    bool document_has_history;
    bool document_has_context;
    bool document_has_voice;
} sv_detail_interaction_bounds_t;

typedef struct {
    bool changed;
    bool submit_waiting_option;
    uint8_t selected_option_index;
} sv_detail_interaction_result_t;

typedef struct {
    sv_detail_page_t page;
    sv_detail_waiting_focus_t waiting_focus;
    /* The question whose first option takes the focus as soon as it is fully
     * visible; 0 once an option has had the focus, or when none may take it
     * without a move down. */
    uint64_t first_focus_waiting_id;
    bool is_waiting;
    bool has_done;
    bool submission_unconfirmed;
    bool submission_failed;
    bool host_session_active;
    /* Demo-only: the frame follows the joystick on the Screen and does not
     * reflect the Mac window position. host_focus_y is the frame offset in
     * pixels; past the top the outline scrolls by host_focus_scroll pixels. */
    uint16_t host_focus_y;
    uint16_t host_focus_scroll;
    uint8_t checked_options;
    uint32_t adopted_dictation_round;
    bool other_listening, other_failed;
    char other_text[1025];
    uint8_t option_count;
    uint8_t selected_option_index;
    int32_t main_scroll_y;
    int32_t main_scroll_max;
    int32_t question_scroll_max;
    int32_t history_scroll_y;
    int32_t history_scroll_max;
    int32_t context_scroll_y;
    int32_t context_scroll_max;
    bool document_enabled;
    int32_t document_scroll_y;
    int32_t document_scroll_max;
    int32_t document_history_start;
    int32_t document_main_start;
    int32_t document_context_start;
    int32_t document_voice_start;
    int32_t document_waiting_options_start;
    int32_t document_waiting_option_step;
    sv_detail_waiting_option_layout_t document_waiting_options;
    uint64_t document_waiting_id;
    int32_t document_waiting_first_visible_y;
    bool document_has_history;
    bool document_has_context;
    bool document_has_voice;
} sv_detail_interaction_t;

/* The local Done control follows the projected answer and Back rows. */
uint8_t sv_detail_waiting_row_count(const sv_detail_interaction_t *state);
bool sv_detail_waiting_has_options(const sv_host_task_t *task);
bool sv_detail_waiting_has_done(const sv_host_task_t *task);
bool sv_detail_waiting_can_open(const sv_host_task_t *task);
bool sv_detail_waiting_can_skip(const sv_host_task_t *task);
bool sv_detail_waiting_can_submit(const sv_host_task_t *task,
                                 const sv_detail_interaction_t *state,
                                 uint8_t choices);

void sv_detail_interaction_init(sv_detail_interaction_t *state,
                                bool is_waiting,
                                uint8_t option_count,
                                uint8_t selected_option_index);
void sv_detail_interaction_set_bounds(sv_detail_interaction_t *state,
                                      int32_t main_scroll_max,
                                      int32_t question_scroll_max,
                                      int32_t context_scroll_max);
void sv_detail_interaction_apply_bounds(
    sv_detail_interaction_t *state,
    const sv_detail_interaction_bounds_t *bounds);
/* True until the rendered geometry of a newly opened question is applied. The
 * owner applies the bounds again after the frame that renders the question. */
bool sv_detail_interaction_awaits_question_bounds(
    const sv_detail_interaction_t *state);
void sv_detail_interaction_set_main_scroll(sv_detail_interaction_t *state,
                                           int32_t scroll_y);
sv_detail_interaction_result_t sv_detail_interaction_handle(
    sv_detail_interaction_t *state,
    sv_detail_input_t input);

/* Enter or leave the Host session hint. Entering places the focus frame at
 * the bottom of the outline, where the latest conversation lines are. */
void sv_detail_interaction_set_host_session(sv_detail_interaction_t *state,
                                            bool active);
/* Move the Host focus by delta_px, up when negative. The frame moves first;
 * at the top Up scrolls the outline, and at the bottom Down scrolls it back.
 * Returns false when the session is inactive or nothing moved. */
bool sv_detail_interaction_move_host_focus(sv_detail_interaction_t *state,
                                           int32_t delta_px);

/* Apply a bounded pixel delta without changing the active detail surface. */
sv_detail_interaction_result_t sv_detail_interaction_scroll(
    sv_detail_interaction_t *state,
    int32_t delta_y);

#ifdef __cplusplus
}
#endif
