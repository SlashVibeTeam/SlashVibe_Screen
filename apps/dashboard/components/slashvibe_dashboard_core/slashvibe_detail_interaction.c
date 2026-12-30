#include "slashvibe_detail_interaction.h"

#include <stddef.h>

uint8_t sv_detail_waiting_row_count(const sv_detail_interaction_t *state)
{
    return state == NULL ? 0U : state->option_count + (state->has_done ? 1U : 0U);
}

static bool waiting_task(const sv_host_task_t *task)
{
    return task != NULL && task->waiting.has_waiting && task->waiting.waiting_id != 0U &&
           (task->state == SV_HOST_TASK_INPUT || task->state == SV_HOST_TASK_APPROVE);
}

bool sv_detail_waiting_has_options(const sv_host_task_t *task)
{
    if(!waiting_task(task) || task->waiting.question[0] == '\0' ||
       task->waiting.option_count < SV_HOST_MIN_WAITING_OPTIONS ||
       task->waiting.option_count > SV_HOST_MAX_WAITING_ROWS) {
        return false;
    }

    const sv_host_waiting_t *waiting = &task->waiting;
    for(uint8_t i = 0; i < waiting->option_count; ++i) {
        const sv_host_waiting_option_t *option = &waiting->options[i];
        if(!option->option_id || option->label[0] == '\0') return false;
        if(option->kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK) {
            if(!waiting->can_go_back || i == 0 || i + 1U != waiting->option_count) {
                return false;
            }
        } else if(i >= SV_HOST_MAX_WAITING_OPTIONS ||
                  (option->kind != SV_HOST_WAITING_OPTION_NORMAL &&
                   option->kind != SV_HOST_WAITING_OPTION_OTHER)) {
            return false;
        }
        for(uint8_t j = 0; j < i; ++j) {
            if(option->option_id == waiting->options[j].option_id) return false;
        }
    }
    return true;
}

bool sv_detail_waiting_has_done(const sv_host_task_t *task)
{
    return sv_detail_waiting_has_options(task) && task->state == SV_HOST_TASK_INPUT &&
           task->waiting.question_type == 2U;
}

bool sv_detail_waiting_can_open(const sv_host_task_t *task)
{
    return task != NULL && task->waiting.can_open_host_session;
}

bool sv_detail_waiting_can_skip(const sv_host_task_t *task)
{
    return waiting_task(task) && task->waiting.can_skip && !task->waiting.completing_on_mac;
}

bool sv_detail_waiting_can_submit(const sv_host_task_t *task,
                                 const sv_detail_interaction_t *state,
                                 uint8_t choices)
{
    if(!sv_detail_waiting_has_options(task) || !choices ||
       task->waiting.completing_on_mac || state == NULL) {
        return false;
    }
    for(uint8_t i = 0; i < task->waiting.option_count; ++i) {
        uint8_t bit = (uint8_t)(1U << i);
        if(!(choices & bit)) continue;
        switch(task->waiting.options[i].kind) {
        case SV_HOST_WAITING_OPTION_NORMAL:
            break;
        case SV_HOST_WAITING_OPTION_OTHER:
            if(state->other_listening || !state->adopted_dictation_round || !state->other_text[0]) {
                return false;
            }
            break;
        default:
            return false;
        }
        choices &= (uint8_t)~bit;
    }
    return choices == 0U;
}

static int32_t clamp_scroll(int32_t value, int32_t maximum)
{
    if(maximum < 0) maximum = 0;
    if(value < 0) return 0;
    return value > maximum ? maximum : value;
}

static sv_detail_interaction_result_t result(bool changed);

static bool document_mode(const sv_detail_interaction_t *state)
{
    return state != NULL && state->document_enabled;
}

static void document_sync_legacy_positions(sv_detail_interaction_t *state)
{
    if(state == NULL || !document_mode(state)) return;
    int32_t y = state->document_scroll_y;
    state->main_scroll_y = clamp_scroll(
        y - state->document_main_start, state->main_scroll_max);
    state->history_scroll_y = clamp_scroll(
        y - state->document_history_start, state->history_scroll_max);
    state->context_scroll_y = clamp_scroll(
        y - state->document_context_start, state->context_scroll_max);
}

static void document_update_page(sv_detail_interaction_t *state)
{
    if(state == NULL || !document_mode(state)) return;
    int32_t y = state->document_scroll_y;
    sv_detail_page_t page = SV_DETAIL_PAGE_MAIN;
    int32_t best_start = state->document_main_start <= y ?
        state->document_main_start : -1;
    if(state->document_has_history &&
       state->document_history_start <= y &&
       state->document_history_start > best_start) {
        page = SV_DETAIL_PAGE_HISTORY;
        best_start = state->document_history_start;
    }
    state->page = page;
}

static int32_t waiting_options_entry_y(
    const sv_detail_interaction_t *state)
{
    if(state == NULL || !document_mode(state) || !state->is_waiting ||
       state->option_count == 0U) {
        return -1;
    }
    return clamp_scroll(state->document_waiting_options_start,
                        state->document_scroll_max);
}

static int32_t selected_option_scroll_y(const sv_detail_interaction_t *state)
{
    uint8_t index = state->selected_option_index;
    int32_t offset = index < state->document_waiting_options.count ?
        state->document_waiting_options.offsets[index] :
        index * state->document_waiting_option_step;
    return clamp_scroll(state->document_waiting_options_start + offset,
                        state->document_scroll_max);
}

static void focus_first_option(sv_detail_interaction_t *state)
{
    state->waiting_focus = SV_DETAIL_WAITING_OPTIONS;
    state->selected_option_index = 0U;
    state->first_focus_waiting_id = 0U;
}

/* A new question focuses its first option once the whole row is visible. A row
 * that cannot fit takes the focus where a move down would give it. */
static void focus_visible_first_option(sv_detail_interaction_t *state)
{
    const int32_t entry_y = waiting_options_entry_y(state);
    if(state->first_focus_waiting_id == 0U || entry_y < 0 ||
       state->first_focus_waiting_id != state->document_waiting_id ||
       state->page != SV_DETAIL_PAGE_MAIN) {
        return;
    }
    const int32_t visible_y = state->document_waiting_first_visible_y;
    if(state->document_scroll_y >= (visible_y < entry_y ? visible_y : entry_y)) {
        focus_first_option(state);
    }
}

static sv_detail_interaction_result_t document_move(
    sv_detail_interaction_t *state,
    int32_t delta_y,
    bool allow_waiting_options)
{
    if(state == NULL || !document_mode(state) || delta_y == 0) {
        return result(false);
    }
    if(state->is_waiting && state->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
       !allow_waiting_options) {
        return result(false);
    }
    int32_t maximum = state->document_scroll_max;
    int32_t options_entry_y = waiting_options_entry_y(state);
    if(state->is_waiting &&
       state->waiting_focus == SV_DETAIL_WAITING_QUESTION &&
       options_entry_y >= 0 && maximum > options_entry_y) {
        maximum = options_entry_y;
    }
    int64_t candidate = (int64_t)state->document_scroll_y + delta_y;
    int32_t next = candidate <= 0 ? 0 :
                   candidate >= maximum ? maximum : (int32_t)candidate;
    bool changed = next != state->document_scroll_y;
    state->document_scroll_y = next;
    document_sync_legacy_positions(state);
    document_update_page(state);
    return result(changed);
}

void sv_detail_interaction_init(sv_detail_interaction_t *state,
                                bool is_waiting,
                                uint8_t option_count,
                                uint8_t selected_option_index)
{
    if(state == NULL) return;
    *state = (sv_detail_interaction_t) {
        .page = SV_DETAIL_PAGE_MAIN,
        .waiting_focus = SV_DETAIL_WAITING_QUESTION,
        .is_waiting = is_waiting,
        .option_count = option_count,
        .selected_option_index = selected_option_index < option_count ?
                                 selected_option_index : 0,
    };
}

void sv_detail_interaction_set_bounds(sv_detail_interaction_t *state,
                                      int32_t main_scroll_max,
                                      int32_t question_scroll_max,
                                      int32_t context_scroll_max)
{
    sv_detail_interaction_apply_bounds(
        state,
        &(sv_detail_interaction_bounds_t) {
            .main_scroll_max = main_scroll_max,
            .question_scroll_max = question_scroll_max,
            .context_scroll_max = context_scroll_max,
        });
}

void sv_detail_interaction_apply_bounds(
    sv_detail_interaction_t *state,
    const sv_detail_interaction_bounds_t *bounds)
{
    if(state == NULL || bounds == NULL) return;
    bool was_document_enabled = state->document_enabled;
    const uint8_t focused = state->selected_option_index;
    const bool follow_row = was_document_enabled && state->is_waiting &&
        state->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
        focused < state->document_waiting_options.count &&
        focused < bounds->document_waiting_options.count &&
        (state->document_waiting_options.offsets[focused] != bounds->document_waiting_options.offsets[focused] ||
         state->document_waiting_options.read_tail[focused] != bounds->document_waiting_options.read_tail[focused]);
    const int32_t read_offset = follow_row ? state->document_scroll_y - selected_option_scroll_y(state) : 0;
    state->main_scroll_max = bounds->main_scroll_max > 0 ?
                             bounds->main_scroll_max : 0;
    state->question_scroll_max = bounds->question_scroll_max > 0 ?
                                 bounds->question_scroll_max : 0;
    if(state->question_scroll_max > state->main_scroll_max) {
        state->question_scroll_max = state->main_scroll_max;
    }
    state->history_scroll_max = bounds->history_scroll_max > 0 ?
                                bounds->history_scroll_max : 0;
    state->context_scroll_max = bounds->context_scroll_max > 0 ?
                                bounds->context_scroll_max : 0;
    state->document_enabled = bounds->document_enabled;
    state->document_scroll_max = bounds->document_scroll_max > 0 ?
                                 bounds->document_scroll_max : 0;
    state->document_history_start = bounds->document_history_start > 0 ?
                                    bounds->document_history_start : 0;
    state->document_main_start = bounds->document_main_start > 0 ?
                                 bounds->document_main_start : 0;
    state->document_context_start = bounds->document_context_start > 0 ?
                                    bounds->document_context_start : 0;
    state->document_voice_start = bounds->document_voice_start > 0 ?
                                  bounds->document_voice_start : 0;
    state->document_waiting_options_start =
        bounds->document_waiting_options_start > 0 ?
            bounds->document_waiting_options_start : 0;
    state->document_waiting_option_step =
        bounds->document_waiting_option_step > 0 ?
            bounds->document_waiting_option_step : 0;
    state->document_waiting_options = bounds->document_waiting_options;
    if(state->document_waiting_options.count > SV_DETAIL_MAX_WAITING_ROWS) {
        state->document_waiting_options.count = SV_DETAIL_MAX_WAITING_ROWS;
    }
    state->document_waiting_id = bounds->document_waiting_id;
    state->document_waiting_first_visible_y =
        bounds->document_waiting_first_visible_y > 0 ?
            bounds->document_waiting_first_visible_y : 0;
    state->document_has_history = bounds->document_has_history;
    state->document_has_context = bounds->document_has_context;
    state->document_has_voice = bounds->document_has_voice;
    if(document_mode(state)) {
        if(!was_document_enabled) {
            state->document_scroll_y = state->document_main_start;
        } else if(follow_row) {
            /* Keep the reading position in a long option when Other pushes later rows and Done down. */
            state->document_scroll_y = selected_option_scroll_y(state) +
                clamp_scroll(read_offset, state->document_waiting_options.read_tail[focused]);
        }
        state->document_scroll_y = clamp_scroll(
            state->document_scroll_y, state->document_scroll_max);
        document_sync_legacy_positions(state);
        document_update_page(state);
    }
    state->main_scroll_y = clamp_scroll(state->main_scroll_y, state->main_scroll_max);
    state->history_scroll_y = clamp_scroll(state->history_scroll_y,
                                           state->history_scroll_max);
    state->context_scroll_y = clamp_scroll(state->context_scroll_y,
                                           state->context_scroll_max);
    focus_visible_first_option(state);
}

bool sv_detail_interaction_awaits_question_bounds(
    const sv_detail_interaction_t *state)
{
    return state != NULL && state->first_focus_waiting_id != 0U &&
           state->first_focus_waiting_id != state->document_waiting_id;
}

void sv_detail_interaction_set_main_scroll(sv_detail_interaction_t *state,
                                           int32_t scroll_y)
{
    if(state == NULL) return;
    state->main_scroll_y = clamp_scroll(scroll_y, state->main_scroll_max);
}

static sv_detail_interaction_result_t result(bool changed)
{
    return (sv_detail_interaction_result_t) {
        .changed = changed,
    };
}

static sv_detail_interaction_result_t handle_up(sv_detail_interaction_t *state)
{
    if(document_mode(state)) {
        if(state->is_waiting && state->waiting_focus == SV_DETAIL_WAITING_OPTIONS) {
            int32_t start = selected_option_scroll_y(state);
            if(state->document_scroll_y > start && state->selected_option_index < state->document_waiting_options.count &&
               state->document_waiting_options.read_tail[state->selected_option_index] > 0) {
                int32_t next = state->document_scroll_y - SV_DETAIL_SCROLL_STEP;
                state->document_scroll_y = next < start ? start : next;
                document_sync_legacy_positions(state);
                return result(true);
            }
            if(state->selected_option_index > 0) {
                state->selected_option_index--;
                state->document_scroll_y = selected_option_scroll_y(state);
                document_sync_legacy_positions(state);
            } else {
                state->waiting_focus = SV_DETAIL_WAITING_QUESTION;
            }
            return result(true);
        }
        if(state->document_has_history &&
           state->page == SV_DETAIL_PAGE_MAIN) {
            if(state->document_scroll_y <= state->document_main_start) {
                state->document_scroll_y = state->document_history_start;
            } else {
                int32_t next = state->document_scroll_y -
                    SV_DETAIL_SCROLL_STEP;
                state->document_scroll_y =
                    next < state->document_main_start ?
                        state->document_main_start : next;
            }
            document_sync_legacy_positions(state);
            document_update_page(state);
            return result(true);
        }
        if(state->page == SV_DETAIL_PAGE_HISTORY) return result(false);
        return document_move(state, -SV_DETAIL_SCROLL_STEP, true);
    }
    if(state->page == SV_DETAIL_PAGE_CONTEXT) {
        int32_t next = clamp_scroll(state->context_scroll_y - SV_DETAIL_CONTEXT_SCROLL_STEP,
                                    state->context_scroll_max);
        bool changed = next != state->context_scroll_y;
        state->context_scroll_y = next;
        return result(changed);
    }

    if(state->page == SV_DETAIL_PAGE_HISTORY) {
        if(state->history_scroll_y > 0) {
            state->history_scroll_y = clamp_scroll(
                state->history_scroll_y - SV_DETAIL_SCROLL_STEP,
                state->history_scroll_max);
            return result(true);
        }
        state->page = SV_DETAIL_PAGE_CONTEXT;
        state->context_scroll_y = 0;
        return result(true);
    }

    if(state->is_waiting && state->waiting_focus == SV_DETAIL_WAITING_OPTIONS) {
        if(state->selected_option_index > 0) {
            state->selected_option_index--;
        } else {
            state->waiting_focus = SV_DETAIL_WAITING_QUESTION;
        }
        return result(true);
    }

    if(state->main_scroll_y > 0) {
        state->main_scroll_y = clamp_scroll(state->main_scroll_y - SV_DETAIL_SCROLL_STEP,
                                            state->main_scroll_max);
        return result(true);
    }

    /* Before the renderer has document geometry, an absent History must
     * still be a hard top boundary rather than a legacy navigation target. */
    if(!state->document_has_history) return result(false);
    state->page = SV_DETAIL_PAGE_HISTORY;
    return result(true);
}

static sv_detail_interaction_result_t handle_down(sv_detail_interaction_t *state)
{
    if(document_mode(state)) {
        if(state->document_has_history &&
           state->page == SV_DETAIL_PAGE_HISTORY) {
            state->document_scroll_y = state->document_main_start;
            document_sync_legacy_positions(state);
            document_update_page(state);
            return result(true);
        }
        if(state->is_waiting &&
           state->waiting_focus == SV_DETAIL_WAITING_QUESTION &&
           waiting_options_entry_y(state) >= 0 &&
           state->document_scroll_y >= waiting_options_entry_y(state)) {
            if(state->option_count > 0U) {
                focus_first_option(state);
                return result(true);
            }
        }
        if(state->is_waiting &&
           state->waiting_focus == SV_DETAIL_WAITING_OPTIONS) {
            if(state->selected_option_index < state->document_waiting_options.count) {
                int32_t tail = state->document_waiting_options.read_tail[state->selected_option_index];
                int32_t end = clamp_scroll(selected_option_scroll_y(state) + tail, state->document_scroll_max);
                if(tail > 0 && state->document_scroll_y < end) {
                    int32_t next = state->document_scroll_y + SV_DETAIL_SCROLL_STEP;
                    state->document_scroll_y = next > end ? end : next;
                    document_sync_legacy_positions(state);
                    return result(true);
                }
            }
            if(state->selected_option_index + 1U < sv_detail_waiting_row_count(state)) {
                state->selected_option_index++;
                state->document_scroll_y = selected_option_scroll_y(state);
                document_sync_legacy_positions(state);
                return result(true);
            }
            return result(false);
        }
        sv_detail_interaction_result_t moved = document_move(
            state, SV_DETAIL_SCROLL_STEP, true);
        if(state->is_waiting &&
           state->waiting_focus == SV_DETAIL_WAITING_QUESTION &&
           waiting_options_entry_y(state) >= 0 &&
           state->document_scroll_y >= waiting_options_entry_y(state) &&
           state->option_count > 0U) {
            focus_first_option(state);
            moved.changed = true;
        }
        focus_visible_first_option(state);
        return moved;
    }
    if(state->page == SV_DETAIL_PAGE_CONTEXT) {
        if(state->context_scroll_y < state->context_scroll_max) {
            state->context_scroll_y = clamp_scroll(
                state->context_scroll_y + SV_DETAIL_CONTEXT_SCROLL_STEP,
                state->context_scroll_max);
        } else {
            state->page = SV_DETAIL_PAGE_HISTORY;
        }
        return result(true);
    }

    if(state->page == SV_DETAIL_PAGE_HISTORY) {
        if(state->history_scroll_y < state->history_scroll_max) {
            state->history_scroll_y = clamp_scroll(
                state->history_scroll_y + SV_DETAIL_SCROLL_STEP,
                state->history_scroll_max);
        } else {
            state->page = SV_DETAIL_PAGE_MAIN;
            state->main_scroll_y = 0;
            if(state->is_waiting) {
                state->waiting_focus = SV_DETAIL_WAITING_QUESTION;
            }
        }
        return result(true);
    }

    if(state->is_waiting) {
        if(state->waiting_focus == SV_DETAIL_WAITING_QUESTION) {
            if(state->main_scroll_y < state->question_scroll_max) {
                state->main_scroll_y = clamp_scroll(
                    state->main_scroll_y + SV_DETAIL_SCROLL_STEP,
                    state->question_scroll_max);
            } else if(state->option_count > 0) {
                focus_first_option(state);
            }
            return result(true);
        }
        if(state->selected_option_index + 1U < sv_detail_waiting_row_count(state)) {
            state->selected_option_index++;
            return result(true);
        }
        return result(false);
    }

    int32_t next = clamp_scroll(state->main_scroll_y + SV_DETAIL_SCROLL_STEP,
                                state->main_scroll_max);
    bool changed = next != state->main_scroll_y;
    state->main_scroll_y = next;
    return result(changed);
}

static int32_t *scroll_position(sv_detail_interaction_t *state)
{
    if(state->page == SV_DETAIL_PAGE_HISTORY) return &state->history_scroll_y;
    if(state->page == SV_DETAIL_PAGE_CONTEXT) return &state->context_scroll_y;
    return &state->main_scroll_y;
}

static int32_t scroll_maximum(const sv_detail_interaction_t *state)
{
    if(state->is_waiting && state->page == SV_DETAIL_PAGE_MAIN) {
        return state->question_scroll_max;
    }
    if(state->page == SV_DETAIL_PAGE_HISTORY) return state->history_scroll_max;
    if(state->page == SV_DETAIL_PAGE_CONTEXT) return state->context_scroll_max;
    return state->main_scroll_max;
}

sv_detail_interaction_result_t sv_detail_interaction_scroll(
    sv_detail_interaction_t *state,
    int32_t delta_y)
{
    if(state == NULL || delta_y == 0 ||
       (state->is_waiting &&
        ((!document_mode(state) && state->page != SV_DETAIL_PAGE_MAIN) ||
         state->waiting_focus != SV_DETAIL_WAITING_QUESTION))) {
        return result(false);
    }

    if(document_mode(state)) {
        if(state->document_has_history) {
            if(delta_y < 0 && state->page == SV_DETAIL_PAGE_MAIN) {
                if(state->document_scroll_y <= state->document_main_start) {
                    state->document_scroll_y =
                        state->document_history_start;
                } else {
                    int64_t candidate =
                        (int64_t)state->document_scroll_y + delta_y;
                    state->document_scroll_y =
                        candidate < state->document_main_start ?
                            state->document_main_start : (int32_t)candidate;
                }
                document_sync_legacy_positions(state);
                document_update_page(state);
                return result(true);
            }
            if(delta_y > 0 && state->page == SV_DETAIL_PAGE_HISTORY) {
                state->document_scroll_y = state->document_main_start;
                document_sync_legacy_positions(state);
                document_update_page(state);
                return result(true);
            }
            if(state->page == SV_DETAIL_PAGE_HISTORY) return result(false);
        }
        const sv_detail_interaction_result_t moved = document_move(state, delta_y, false);
        focus_visible_first_option(state);
        return moved;
    }

    int32_t *position = scroll_position(state);
    int32_t maximum = scroll_maximum(state);
    int64_t candidate = (int64_t)*position + delta_y;
    int32_t next = candidate <= 0 ? 0 :
                   candidate >= maximum ? maximum : (int32_t)candidate;
    bool changed = next != *position;
    *position = next;
    return result(changed);
}

sv_detail_interaction_result_t sv_detail_interaction_handle(
    sv_detail_interaction_t *state,
    sv_detail_input_t input)
{
    if(state == NULL) return result(false);
    switch(input) {
    case SV_DETAIL_INPUT_UP:
        return handle_up(state);
    case SV_DETAIL_INPUT_DOWN:
        return handle_down(state);
    case SV_DETAIL_INPUT_ENTER:
        if(state->is_waiting && state->page == SV_DETAIL_PAGE_MAIN &&
           state->waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
           state->selected_option_index < state->option_count) {
            return (sv_detail_interaction_result_t) {
                .submit_waiting_option = true,
                .selected_option_index = state->selected_option_index,
            };
        }
        return result(false);
    case SV_DETAIL_INPUT_RIGHT:
    case SV_DETAIL_INPUT_SKIP:
        return result(false);
    default:
        return result(false);
    }
}

void sv_detail_interaction_set_host_session(sv_detail_interaction_t *state,
                                            bool active)
{
    if(state == NULL) return;
    if(active && !state->host_session_active) {
        state->host_focus_y = SV_DETAIL_HOST_FOCUS_TRAVEL_PX;
        state->host_focus_scroll = 0U;
    }
    state->host_session_active = active;
}

bool sv_detail_interaction_move_host_focus(sv_detail_interaction_t *state,
                                           int32_t delta_px)
{
    if(state == NULL || !state->host_session_active || delta_px == 0) {
        return false;
    }
    int32_t y = state->host_focus_y;
    int32_t scroll = state->host_focus_scroll;
    if(delta_px < 0) {
        /* The frame rises first; what is left scrolls older lines in. */
        int32_t rest = -delta_px;
        const int32_t frame = rest < y ? rest : y;
        y -= frame;
        rest -= frame;
        scroll = scroll + rest > UINT16_MAX ? UINT16_MAX : scroll + rest;
    } else {
        /* The frame returns to the bottom first, then scrolls to the latest. */
        int32_t rest = delta_px;
        const int32_t room = SV_DETAIL_HOST_FOCUS_TRAVEL_PX - y;
        const int32_t frame = rest < room ? rest : room;
        y += frame;
        rest -= frame;
        scroll = rest < scroll ? scroll - rest : 0;
    }
    if(y == state->host_focus_y && scroll == state->host_focus_scroll) return false;
    state->host_focus_y = (uint16_t)y;
    state->host_focus_scroll = (uint16_t)scroll;
    return true;
}
