#include "slashvibe_dashboard_action.h"

#include <stddef.h>
#include <string.h>

#define SV_DASHBOARD_INDEX_NONE UINT8_MAX
#define SV_DASHBOARD_ATTENTION_IDLE_MS 5000U

sv_dashboard_action_t sv_dashboard_action_snapshot(
    const sv_app_workspace_t *workspace)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_SNAPSHOT_CHANGED,
        .value.workspace = workspace,
    };
}

sv_dashboard_action_t sv_dashboard_action_set_page(
    sv_dashboard_core_page_t page)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_SET_PAGE,
        .value.page = page,
    };
}

sv_dashboard_action_t sv_dashboard_action_focus_set(uint8_t index)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_FOCUS_SET,
        .value.focus_index = index,
    };
}

sv_dashboard_action_t sv_dashboard_action_focus_window_target(uint64_t task_id)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_FOCUS_WINDOW_TARGET,
        .value.focus_task_id = task_id,
    };
}

sv_dashboard_action_t sv_dashboard_action_list_up(bool viewport_at_top)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_LIST_UP,
        .value.viewport_at_top = viewport_at_top,
    };
}

sv_dashboard_action_t sv_dashboard_action_simple(sv_dashboard_action_kind_t kind)
{
    return (sv_dashboard_action_t) {.kind = kind};
}

sv_dashboard_action_t sv_dashboard_action_scroll(int32_t intent)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_SCROLL_BY,
        .value.scroll_delta = intent,
    };
}

sv_dashboard_action_t sv_dashboard_action_detail_input(
    sv_detail_input_t input,
    sv_detail_interaction_bounds_t bounds)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_DETAIL_INPUT,
        .value.detail_input = {
            .input = input,
            .bounds = bounds,
        },
    };
}

sv_dashboard_action_t sv_dashboard_action_detail_scroll(
    int32_t delta_y,
    sv_detail_interaction_bounds_t bounds)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_DETAIL_SCROLL_BY,
        .value.detail_scroll = {
            .delta_y = delta_y,
            .bounds = bounds,
        },
    };
}

sv_dashboard_action_t sv_dashboard_action_detail_history_rebase(
    int32_t delta_y,
    sv_detail_interaction_bounds_t bounds)
{
    sv_dashboard_action_t action = sv_dashboard_action_detail_scroll(
        delta_y, bounds);
    action.kind = SV_DASHBOARD_ACTION_DETAIL_HISTORY_REBASE;
    return action;
}

sv_dashboard_action_t sv_dashboard_action_detail_bounds_changed(
    sv_detail_interaction_bounds_t bounds)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_DETAIL_BOUNDS_CHANGED,
        .value.detail_bounds = bounds,
    };
}

sv_dashboard_action_t sv_dashboard_action_detail_intent_rejected(
    uint32_t sequence)
{
    return (sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_DETAIL_INTENT_REJECTED,
        .value.detail_intent_sequence = sequence,
    };
}

static uint8_t selected_index(const sv_dashboard_state_t *state)
{
    return sv_app_workspace_selected_index(state != NULL ? &state->workspace : NULL);
}

static void set_focus_index(sv_dashboard_state_t *state, uint8_t index)
{
    uint8_t count = sv_app_workspace_count(&state->workspace);
    state->focus_task_id = index < count ? state->workspace.tasks[index].task_id : 0U;
}

static const sv_host_task_t *detail_task(const sv_dashboard_state_t *state)
{
    uint8_t index = sv_dashboard_state_detail_index(state);
    return state != NULL && index != SV_DASHBOARD_INDEX_NONE ?
        &state->workspace.tasks[index] : NULL;
}

static uint8_t waiting_option_index_or_none(const sv_host_task_t *task,
                                            uint64_t option_id)
{
    if(!sv_detail_waiting_has_options(task) || option_id == 0U) {
        return SV_DASHBOARD_INDEX_NONE;
    }
    for(uint8_t index = 0U; index < task->waiting.option_count; ++index) {
        if(task->waiting.options[index].option_id == option_id) return index;
    }
    return SV_DASHBOARD_INDEX_NONE;
}

static uint8_t waiting_option_index(const sv_host_task_t *task,
                                    uint64_t option_id)
{
    uint8_t index = waiting_option_index_or_none(task, option_id);
    return index != SV_DASHBOARD_INDEX_NONE ? index : 0U;
}

static uint64_t selected_interaction_option_id(
    const sv_host_task_t *task,
    const sv_detail_interaction_t *interaction)
{
    if(!sv_detail_waiting_has_options(task) || interaction == NULL ||
       !interaction->is_waiting ||
       interaction->selected_option_index >= task->waiting.option_count) {
        return 0U;
    }
    return task->waiting.options[interaction->selected_option_index].option_id;
}

typedef struct {
    uint64_t id;
    sv_host_waiting_option_kind_t kind;
} waiting_answer_identity_t;

static void remap_waiting_choices(
    sv_detail_interaction_t *interaction, const sv_host_task_t *task,
    const waiting_answer_identity_t previous[SV_HOST_MAX_WAITING_OPTIONS])
{
    const uint8_t old_choices = interaction->checked_options;
    uint8_t choices = 0;
    bool other_preserved = false;
    for(uint8_t index = 0; index < task->waiting.option_count; ++index) {
        const sv_host_waiting_option_t *option = &task->waiting.options[index];
        if(option->kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK) continue;
        for(uint8_t old_index = 0; old_index < SV_HOST_MAX_WAITING_OPTIONS; ++old_index) {
            if(option->option_id != previous[old_index].id ||
               option->kind != previous[old_index].kind) continue;
            if(old_choices & (1U << old_index)) {
                choices |= (uint8_t)(1U << index);
            }
            other_preserved |= option->kind == SV_HOST_WAITING_OPTION_OTHER;
            break;
        }
    }
    if(!interaction->has_done && (choices & (choices - 1U)) != 0U) {
        choices = 0U;
    }
    interaction->checked_options = choices;
    if(!other_preserved) {
        interaction->adopted_dictation_round = 0U;
        interaction->other_listening = false;
        interaction->other_failed = false;
        memset(interaction->other_text, 0, sizeof(interaction->other_text));
    }
}

static void reset_detail_interaction(sv_dashboard_state_t *state,
                                     const sv_host_task_t *task)
{
    bool waiting = sv_detail_waiting_has_options(task);
    uint8_t selected = waiting ?
        waiting_option_index(task, task->waiting.selected_option_id) : 0U;
    sv_detail_interaction_init(&state->detail_interaction,
                               waiting,
                               waiting ? task->waiting.option_count : 0U,
                               selected);
    state->detail_interaction.has_done = sv_detail_waiting_has_done(task);
    /* An approval starts on the operation, so that KEY2 cannot allow it before
     * the user moves to an answer. */
    if(waiting && task->state != SV_HOST_TASK_APPROVE) {
        state->detail_interaction.first_focus_waiting_id = task->waiting.waiting_id;
    }
    if(waiting && task->waiting.draft.choices) {
        state->detail_interaction.checked_options = task->waiting.draft.choices;
        state->detail_interaction.adopted_dictation_round = task->waiting.draft.dictation_round;
        memcpy(state->detail_interaction.other_text, task->waiting.draft.text,
               sizeof(state->detail_interaction.other_text));
    }
    state->detail_input_latch_header = false;
    state->detail_scroll_continuous = false;
}

/* A question answered on the Mac is replaced with no transition to block input.
 * A KEY2 already on its way to the old question must not answer the new one. */
static void guard_first_focus(sv_dashboard_state_t *state)
{
    enum { GUARD_MS = 300 };
    const uint32_t until = state->clock_ms + GUARD_MS;
    state->first_focus_guard_until_ms = until != 0U ? until : 1U;
}

static bool first_focus_is_guarded(sv_dashboard_state_t *state)
{
    if(state->first_focus_guard_until_ms != 0U &&
       (int32_t)(state->clock_ms - state->first_focus_guard_until_ms) >= 0) {
        state->first_focus_guard_until_ms = 0U;
    }
    return state->first_focus_guard_until_ms != 0U;
}

static sv_detail_interaction_bounds_t detail_interaction_bounds(
    const sv_detail_interaction_t *interaction)
{
    if(interaction == NULL) return (sv_detail_interaction_bounds_t) {0};
    return (sv_detail_interaction_bounds_t) {
        .main_scroll_max = interaction->main_scroll_max,
        .question_scroll_max = interaction->question_scroll_max,
        .history_scroll_max = interaction->history_scroll_max,
        .context_scroll_max = interaction->context_scroll_max,
        .document_enabled = interaction->document_enabled,
        .document_scroll_max = interaction->document_scroll_max,
        .document_history_start = interaction->document_history_start,
        .document_main_start = interaction->document_main_start,
        .document_context_start = interaction->document_context_start,
        .document_voice_start = interaction->document_voice_start,
        .document_waiting_options_start =
            interaction->document_waiting_options_start,
        .document_waiting_option_step =
            interaction->document_waiting_option_step,
        .document_waiting_options = interaction->document_waiting_options,
        .document_waiting_id = interaction->document_waiting_id,
        .document_waiting_first_visible_y =
            interaction->document_waiting_first_visible_y,
        .document_has_history = interaction->document_has_history,
        .document_has_context = interaction->document_has_context,
        .document_has_voice = interaction->document_has_voice,
    };
}

static void clear_detail(sv_dashboard_state_t *state)
{
    state->detail_task_id = 0U;
    reset_detail_interaction(state, NULL);
    state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
    memset(&state->waiting_submission, 0, sizeof(state->waiting_submission));
    memset(&state->waiting_transition, 0, sizeof(state->waiting_transition));
}

static bool reject_detail_intent(sv_dashboard_state_t *state,
                                 uint32_t sequence)
{
    if(state == NULL || sequence == 0U) return false;

    const bool intent_matches =
        state->detail_intent.kind != SV_DASHBOARD_DETAIL_INTENT_NONE &&
        state->detail_intent.sequence == sequence;
    const bool submission_matches = state->waiting_submission.pending &&
        state->waiting_submission.sequence == sequence;
    if(!intent_matches && !submission_matches) return false;

    if(intent_matches) {
        state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
    }
    if(submission_matches) {
        memset(&state->waiting_submission, 0,
               sizeof(state->waiting_submission));
    }
    return true;
}

static uint32_t next_sequence(uint32_t sequence)
{
    ++sequence;
    return sequence != 0U ? sequence : 1U;
}

static bool issue_detail_intent(sv_dashboard_state_t *state,
                                sv_dashboard_detail_intent_kind_t kind,
                                const sv_host_task_t *task,
                                uint8_t option_index,
                                uint8_t choices)
{
    if(state == NULL || task == NULL || task->task_id == 0U ||
       task->sequence == 0U) {
        return false;
    }

    sv_dashboard_detail_intent_t intent = {
        .kind = kind,
        .task_id = task->task_id,
        .snapshot_sequence = task->sequence,
        .sequence = next_sequence(state->detail_intent.sequence),
    };
    switch(kind) {
    case SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION: {
        if(!sv_detail_waiting_has_options(task) || option_index >= task->waiting.option_count ||
           task->waiting.completing_on_mac) return false;
        const sv_host_waiting_option_t *option = &task->waiting.options[option_index];
        intent.waiting_id = task->waiting.waiting_id;
        intent.option_id = option->option_id;
        intent.option_kind = option->kind;
        if(option->kind != SV_HOST_WAITING_OPTION_NAVIGATION_BACK) {
            if(!sv_detail_waiting_can_submit(task, &state->detail_interaction, choices)) {
                return false;
            }
            intent.choices = choices;
            for(uint8_t i = 0; i < task->waiting.option_count; ++i) {
                if((choices & (1U << i)) && task->waiting.options[i].kind == SV_HOST_WAITING_OPTION_OTHER) {
                    intent.dictation_round = state->detail_interaction.adopted_dictation_round;
                    break;
                }
            }
        }
        break;
    }
    case SV_DASHBOARD_DETAIL_INTENT_SKIP_QUESTION:
        if(!sv_detail_waiting_can_skip(task)) return false;
        intent.waiting_id = task->waiting.waiting_id;
        break;
    case SV_DASHBOARD_DETAIL_INTENT_OPEN_HOST_SESSION:
        if(!sv_detail_waiting_can_open(task)) return false;
        if(task->waiting.has_waiting) {
            intent.waiting_id = task->waiting.waiting_id;
        }
        break;
    default:
        return false;
    }
    state->detail_intent = intent;
    if(kind == SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION ||
       kind == SV_DASHBOARD_DETAIL_INTENT_SKIP_QUESTION) {
        state->waiting_submission = (sv_dashboard_waiting_submission_t) {
            .option_kind = intent.option_kind,
            .task_id = intent.task_id,
            .snapshot_sequence = intent.snapshot_sequence,
            .waiting_id = intent.waiting_id,
            .option_id = intent.option_id,
            .sequence = intent.sequence,
            .pending = true,
        };
    }
    return true;
}

static void reconcile_waiting_submission(
    sv_dashboard_state_t *state,
    const sv_host_task_t *task)
{
    if(state == NULL || !state->waiting_submission.pending) return;

    const sv_dashboard_waiting_submission_t submission =
        state->waiting_submission;
    const bool same_task = task != NULL &&
                           task->task_id == submission.task_id;
    const bool same_waiting_id = same_task && task->waiting.has_waiting &&
                                 task->waiting.waiting_id == submission.waiting_id &&
                                 (task->state == SV_HOST_TASK_INPUT || task->state == SV_HOST_TASK_APPROVE);
    if(same_waiting_id && !task->waiting.completing_on_mac) {
        return;
    }

    if(!same_waiting_id && same_task && sv_detail_waiting_has_options(task)) {
        state->waiting_transition = (sv_dashboard_waiting_transition_t) {
            .kind = submission.option_kind ==
                        SV_HOST_WAITING_OPTION_NAVIGATION_BACK ?
                SV_DASHBOARD_WAITING_TRANSITION_BACK :
                SV_DASHBOARD_WAITING_TRANSITION_FORWARD,
            .task_id = submission.task_id,
            .source_waiting_id = submission.waiting_id,
            .target_waiting_id = task->waiting.waiting_id,
            .option_id = submission.option_id,
            .sequence = submission.sequence,
        };
    }
    memset(&state->waiting_submission, 0, sizeof(state->waiting_submission));
}

static bool is_waiting_state(sv_host_task_state_t state)
{
    return state == SV_HOST_TASK_INPUT || state == SV_HOST_TASK_APPROVE;
}

static sv_host_task_state_t acknowledge_detail_result(sv_dashboard_state_t *state)
{
    if(state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) return SV_HOST_TASK_UNKNOWN;
    uint8_t index = sv_dashboard_state_detail_index(state);
    sv_host_task_state_t viewed_state = index != SV_DASHBOARD_INDEX_NONE ?
        state->workspace.tasks[index].state : SV_HOST_TASK_UNKNOWN;
    if(index != SV_DASHBOARD_INDEX_NONE &&
       (viewed_state == SV_HOST_TASK_CHECK || is_waiting_state(viewed_state)) &&
       !state->attention_viewed[index]) {
        sv_dashboard_state_mark_attention_read(state, index);
        if(state->auto_focus_task_id == state->detail_task_id) {
            state->auto_focus_task_id = 0U;
        }
        return viewed_state;
    }
    return SV_HOST_TASK_UNKNOWN;
}

static bool set_page(sv_dashboard_state_t *state, sv_dashboard_core_page_t page)
{
    page = sv_dashboard_core_page_normalize(page);
    if(page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
       sv_dashboard_state_focused_task(state) == NULL) {
        page = SV_DASHBOARD_CORE_PAGE_LIST;
    }
    bool changed = state->page != page || state->token_expanded ||
                   state->detail_task_id != 0U;
    sv_host_task_state_t viewed_state = SV_HOST_TASK_UNKNOWN;
    if(page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       state->detail_task_id != state->focus_task_id) {
        viewed_state = acknowledge_detail_result(state);
    }
    if(state->page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
       page == SV_DASHBOARD_CORE_PAGE_LIST) {
        uint8_t return_focus = sv_dashboard_state_detail_index(state);
        if(viewed_state != SV_HOST_TASK_UNKNOWN) {
            uint64_t target_id = state->detail_task_id;
            uint8_t target_index = sv_dashboard_state_task_index(state, target_id);
            if(target_index != SV_DASHBOARD_INDEX_NONE) return_focus = target_index;
            if(state->attention_record_count > 0U) {
                state->return_focus_task_id = target_id;
                state->pending_focus_task_id = target_id;
            }
            /* The current task will be retained when returning. The next reminder will be selected by the idle timer. */
            state->focus_override_active = true;
            if(state->attention_record_count == 0U) state->pending_focus_task_id = 0U;
        }
        if(return_focus != SV_DASHBOARD_INDEX_NONE) set_focus_index(state, return_focus);
    }
    state->page = page;
    state->token_expanded = false;
    if(page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        state->detail_task_id = state->focus_task_id;
        reset_detail_interaction(state, detail_task(state));
    } else {
        clear_detail(state);
    }
    return changed;
}

static bool apply_snapshot(sv_dashboard_state_t *state,
                           const sv_app_workspace_t *workspace)
{
    uint8_t old_focus = sv_dashboard_state_focus_index(state);
    uint64_t focus_id = state->focus_task_id;
    bool focus_override_active = state->focus_override_active;
    uint64_t pending_focus_id = state->pending_focus_task_id;
    uint64_t detail_id = state->detail_task_id;
    const sv_host_task_t *old_detail_task = detail_task(state);
    sv_host_task_state_t old_detail_state = old_detail_task != NULL ?
        old_detail_task->state : SV_HOST_TASK_UNKNOWN;
    uint64_t old_waiting_id = old_detail_task != NULL &&
                              old_detail_task->waiting.has_waiting ?
        old_detail_task->waiting.waiting_id : 0U;
    uint64_t old_option_id = selected_interaction_option_id(
        old_detail_task, &state->detail_interaction);
    bool old_was_waiting = sv_detail_waiting_has_options(old_detail_task);
    /* Copy only stable answer identities before replacing the workspace below. */
    waiting_answer_identity_t old_answers[SV_HOST_MAX_WAITING_OPTIONS] = {0};
    if(old_was_waiting) {
        for(uint8_t i = 0; i < old_detail_task->waiting.option_count &&
                           i < SV_HOST_MAX_WAITING_OPTIONS; ++i) {
            const sv_host_waiting_option_t *option = &old_detail_task->waiting.options[i];
            old_answers[i] = (waiting_answer_identity_t) {
                .id = option->option_id,
                .kind = option->kind,
            };
        }
    }
    sv_detail_interaction_t old_interaction = state->detail_interaction;
    bool old_had_done_focus = old_interaction.has_done &&
        old_interaction.waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
        old_interaction.selected_option_index == old_interaction.option_count;
    bool old_latch_header = state->detail_input_latch_header;
    state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
    sv_dashboard_state_copy_workspace(state, workspace);

    uint8_t count = sv_app_workspace_count(&state->workspace);
    if(count == 0U) {
        state->focus_task_id = 0U;
        state->focus_override_active = false;
        state->pending_focus_task_id = 0U;
        clear_detail(state);
        if(state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
            state->page = SV_DASHBOARD_CORE_PAGE_LIST;
        }
        if(workspace == NULL ||
           workspace->connection != SV_APP_CONNECTION_READY) {
            state->token_expanded = false;
        }
        return true;
    }

    uint8_t new_selected_index = selected_index(state);
    uint8_t pending_focus_index = sv_dashboard_state_task_index(
        state, pending_focus_id);
    bool pending_focus_resolved = pending_focus_id != 0U &&
                                  pending_focus_index !=
                                      SV_DASHBOARD_INDEX_NONE;
    state->pending_focus_task_id = 0U;
    bool local_focus_survives = focus_id != 0U &&
                                sv_dashboard_state_task_index(state, focus_id) !=
                                    SV_DASHBOARD_INDEX_NONE;
    if(pending_focus_resolved) {
        set_focus_index(state, pending_focus_index);
        state->focus_override_active = true;
    } else if(local_focus_survives) {
        state->focus_task_id = focus_id;
    } else if(focus_override_active) {
        state->focus_override_active = false;
        if(new_selected_index != SV_DASHBOARD_INDEX_NONE) {
            set_focus_index(state, new_selected_index);
        } else {
            state->focus_task_id = 0U;
        }
    } else {
        state->focus_task_id = focus_id;
    }
    if(sv_dashboard_state_focus_index(state) == SV_DASHBOARD_INDEX_NONE) {
        uint8_t fallback = old_focus < count ? old_focus : selected_index(state);
        if(fallback == SV_DASHBOARD_INDEX_NONE) fallback = 0U;
        set_focus_index(state, fallback);
    }

    state->detail_task_id = detail_id;
    if(detail_id != 0U &&
       sv_dashboard_state_detail_index(state) == SV_DASHBOARD_INDEX_NONE) {
        clear_detail(state);
        state->page = SV_DASHBOARD_CORE_PAGE_LIST;
    } else if(detail_id != 0U) {
        const sv_host_task_t *new_detail_task = detail_task(state);
        reconcile_waiting_submission(state, new_detail_task);
        bool new_is_waiting = sv_detail_waiting_has_options(new_detail_task);
        bool same_waiting = old_was_waiting && new_is_waiting &&
                            old_waiting_id == new_detail_task->waiting.waiting_id;
        bool same_non_waiting_context = !old_was_waiting && !new_is_waiting &&
                                        old_detail_task != NULL &&
                                        old_detail_state == new_detail_task->state;
        if(same_waiting || same_non_waiting_context) {
            state->detail_interaction = old_interaction;
            state->detail_interaction.is_waiting = new_is_waiting;
            state->detail_interaction.has_done = sv_detail_waiting_has_done(new_detail_task);
            state->detail_interaction.option_count = new_is_waiting ?
                new_detail_task->waiting.option_count : 0U;
            if(same_waiting) {
                remap_waiting_choices(&state->detail_interaction, new_detail_task, old_answers);
            }
            if(old_had_done_focus && state->detail_interaction.has_done) {
                state->detail_interaction.selected_option_index = state->detail_interaction.option_count;
            } else {
                state->detail_interaction.selected_option_index = new_is_waiting ?
                    waiting_option_index(new_detail_task, old_option_id) : 0U;
            }
            if(new_detail_task->waiting.completing_on_mac) {
                state->detail_interaction.submission_unconfirmed = false;
                state->detail_interaction.submission_failed = false;
            }
            if(!new_is_waiting) {
                state->detail_interaction.waiting_focus =
                    SV_DETAIL_WAITING_QUESTION;
            }
            state->detail_input_latch_header = old_latch_header;
        } else {
            sv_detail_interaction_bounds_t retained_bounds =
                detail_interaction_bounds(&old_interaction);
            reset_detail_interaction(state, new_detail_task);
            sv_detail_interaction_apply_bounds(&state->detail_interaction,
                                               &retained_bounds);
        }
    }
    return true;
}

static bool confirm_waiting_row(sv_dashboard_state_t *state,
                                const sv_host_task_t *task,
                                sv_detail_interaction_t *interaction)
{
    if(!interaction->is_waiting || task->waiting.completing_on_mac ||
       interaction->page != SV_DETAIL_PAGE_MAIN ||
       interaction->waiting_focus != SV_DETAIL_WAITING_OPTIONS ||
       interaction->selected_option_index >= sv_detail_waiting_row_count(interaction)) {
        return false;
    }

    uint8_t index = interaction->selected_option_index;
    if(interaction->has_done && index == interaction->option_count) {
        uint8_t choices = interaction->checked_options;
        if(!choices) return false;
        uint8_t first = 0;
        while(!(choices & (1U << first))) ++first;
        return issue_detail_intent(state, SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION,
                                   task, first, choices);
    }

    const sv_host_waiting_option_t *option = &task->waiting.options[index];
    const uint8_t bit = (uint8_t)(1U << index);
    if(option->kind == SV_HOST_WAITING_OPTION_NAVIGATION_BACK) {
        return issue_detail_intent(state, SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION,
                                   task, index, 0U);
    }

    if(!interaction->has_done &&
       (option->kind != SV_HOST_WAITING_OPTION_OTHER ||
        sv_detail_waiting_can_submit(task, interaction, bit))) {
        if(!issue_detail_intent(state, SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION,
                                task, index, bit)) return false;
        interaction->checked_options = bit;
        return true;
    }

    if(interaction->has_done) {
        interaction->checked_options ^= bit;
    } else {
        interaction->checked_options = bit;
    }
    bool other_checked = false;
    for(uint8_t i = 0; i < interaction->option_count; ++i) {
        if((interaction->checked_options & (1U << i)) &&
           task->waiting.options[i].kind == SV_HOST_WAITING_OPTION_OTHER) {
            other_checked = true;
            break;
        }
    }
    if(!other_checked) {
        interaction->other_listening = false;
        interaction->other_failed = false;
    }
    state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
    return true;
}

static bool reduce_detail_input(
    sv_dashboard_state_t *state,
    const sv_dashboard_detail_input_action_t *detail_input)
{
    if(state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       detail_input->input > SV_DETAIL_INPUT_SKIP) {
        return false;
    }
    const sv_host_task_t *task = detail_task(state);
    if(task == NULL) return false;
    if(state->waiting_submission.pending && detail_input->input != SV_DETAIL_INPUT_RIGHT) {
        return false;
    }

    sv_detail_interaction_t interaction = state->detail_interaction;
    sv_detail_interaction_apply_bounds(&interaction, &detail_input->bounds);
    sv_detail_page_t original_page = state->detail_interaction.page;
    uint32_t original_sequence = state->detail_intent.sequence;
    /* These bounds can focus the first option before any frame showed it. Such
     * an input only shows the focus; it neither moves nor confirms it. */
    const bool shows_focus =
        interaction.waiting_focus != state->detail_interaction.waiting_focus;
    if(shows_focus) guard_first_focus(state);

    switch(detail_input->input) {
    case SV_DETAIL_INPUT_ENTER:
        if(shows_focus) {
            state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
            break;
        }
        if(first_focus_is_guarded(state) ||
           !confirm_waiting_row(state, task, &interaction)) return false;
        break;
    case SV_DETAIL_INPUT_RIGHT:
        if(!issue_detail_intent(state, SV_DASHBOARD_DETAIL_INTENT_OPEN_HOST_SESSION,
                                task, 0U, 0U)) return false;
        break;
    case SV_DETAIL_INPUT_SKIP:
        if(!issue_detail_intent(state, SV_DASHBOARD_DETAIL_INTENT_SKIP_QUESTION,
                                task, 0U, 0U)) return false;
        break;
    case SV_DETAIL_INPUT_UP:
    case SV_DETAIL_INPUT_DOWN: {
        if(!shows_focus &&
           !sv_detail_interaction_handle(&interaction, detail_input->input).changed) {
            return false;
        }
        if(!shows_focus) state->first_focus_guard_until_ms = 0U;
        state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
        break;
    }
    default:
        return false;
    }

    if(state->detail_intent.sequence != original_sequence) {
        interaction.submission_unconfirmed = false;
        interaction.submission_failed = false;
    }
    state->detail_interaction = interaction;
    state->detail_input = detail_input->input;
    state->detail_input_sequence = next_sequence(state->detail_input_sequence);
    state->detail_input_latch_header =
        (detail_input->input == SV_DETAIL_INPUT_UP ||
         detail_input->input == SV_DETAIL_INPUT_DOWN) &&
        !(task->state == SV_HOST_TASK_ERROR &&
          original_page == SV_DETAIL_PAGE_MAIN &&
          detail_input->input == SV_DETAIL_INPUT_DOWN);
    state->detail_scroll_continuous = false;
    return true;
}

static bool reduce_detail_scroll(
    sv_dashboard_state_t *state,
    const sv_dashboard_detail_scroll_action_t *detail_scroll)
{
    if(state == NULL || detail_scroll == NULL ||
       state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       detail_scroll->delta_y == 0) {
        return false;
    }
    const sv_host_task_t *task = detail_task(state);
    if(task == NULL) return false;
    if(state->waiting_submission.pending) return false;

    sv_detail_interaction_t interaction = state->detail_interaction;
    sv_detail_interaction_apply_bounds(&interaction,
                                       &detail_scroll->bounds);
    sv_detail_interaction_result_t result = sv_detail_interaction_scroll(
        &interaction, detail_scroll->delta_y);
    if(!result.changed) return false;

    state->detail_interaction = interaction;
    state->detail_input = detail_scroll->delta_y > 0 ?
                          SV_DETAIL_INPUT_DOWN : SV_DETAIL_INPUT_UP;
    state->detail_input_sequence = next_sequence(state->detail_input_sequence);
    state->detail_input_latch_header = true;
    state->detail_scroll_continuous = true;
    state->detail_intent.kind = SV_DASHBOARD_DETAIL_INTENT_NONE;
    return true;
}

static bool reduce_detail_history_rebase(
    sv_dashboard_state_t *state,
    const sv_dashboard_detail_scroll_action_t *detail_scroll)
{
    if(state == NULL || detail_scroll == NULL ||
       state->page != SV_DASHBOARD_CORE_PAGE_DETAIL ||
       detail_scroll->delta_y == 0) {
        return false;
    }
    sv_detail_interaction_t interaction = state->detail_interaction;
    if(interaction.document_enabled || detail_scroll->bounds.document_enabled) {
        bool was_document_enabled = interaction.document_enabled;
        int32_t previous = interaction.document_scroll_y;
        sv_detail_interaction_apply_bounds(&interaction,
                                           &detail_scroll->bounds);
        if(was_document_enabled) {
            int64_t candidate = (int64_t)previous + detail_scroll->delta_y;
            interaction.document_scroll_y = candidate <= 0 ? 0 :
                candidate >= interaction.document_scroll_max ?
                    interaction.document_scroll_max : (int32_t)candidate;
            sv_detail_interaction_apply_bounds(&interaction,
                                               &detail_scroll->bounds);
        }
        if(was_document_enabled &&
           interaction.document_scroll_y == previous) {
            return false;
        }
        state->detail_interaction = interaction;
        state->detail_rebase_sequence = next_sequence(
            state->detail_rebase_sequence);
        state->detail_scroll_continuous = false;
        return true;
    }
    if(interaction.page != SV_DETAIL_PAGE_HISTORY) return false;
    int32_t previous = interaction.history_scroll_y;
    int64_t candidate = (int64_t)previous + detail_scroll->delta_y;
    sv_detail_interaction_apply_bounds(&interaction,
                                       &detail_scroll->bounds);
    interaction.history_scroll_y = candidate <= 0 ? 0 :
        candidate >= interaction.history_scroll_max ?
            interaction.history_scroll_max : (int32_t)candidate;
    if(interaction.history_scroll_y == previous) return false;

    state->detail_interaction = interaction;
    state->detail_rebase_sequence = next_sequence(
        state->detail_rebase_sequence);
    state->detail_scroll_continuous = false;
    return true;
}

static bool reduce_detail_bounds_changed(
    sv_dashboard_state_t *state,
    const sv_detail_interaction_bounds_t *bounds)
{
    if(state == NULL || bounds == NULL ||
       state->page != SV_DASHBOARD_CORE_PAGE_DETAIL) {
        return false;
    }
    sv_detail_interaction_t interaction = state->detail_interaction;
    sv_detail_interaction_apply_bounds(&interaction, bounds);
    if(memcmp(&interaction,
              &state->detail_interaction,
              sizeof(interaction)) == 0) {
        return false;
    }
    if(interaction.waiting_focus != state->detail_interaction.waiting_focus) {
        guard_first_focus(state);
    }
    state->detail_interaction = interaction;
    return true;
}

/* Automatic focusing only sends local selection/window requests, without triggering the opening of details or host sessions. */
static bool tick_attention(sv_dashboard_state_t *state, uint32_t now_ms)
{
    state->clock_ms = now_ms;
    if(!state->clock_initialized) {
        state->clock_initialized = true;
        state->last_input_ms = now_ms;
    }
    if(state->workspace.connection != SV_APP_CONNECTION_READY ||
       state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
       (state->workspace.voice_overlay.present &&
        state->workspace.voice_overlay.phase != SV_HOST_VOICE_NONE)) {
        state->last_input_ms = now_ms;
        return false;
    }
    if(state->pending_focus_task_id != 0U) return false;
    uint64_t waiting = sv_dashboard_state_first_unread(state, SV_HOST_TASK_INPUT);
    uint64_t ready = sv_dashboard_state_first_unread(state, SV_HOST_TASK_CHECK);
    if(state->auto_focus_task_id != 0U) {
        /* The current session is independent of the head of the queue: neither content completion nor notifications from later arrivals can interrupt the focus.
         * Only after viewing, processing, being read on the computer, or when the reminder becomes invalid will the idle timer start again. */
        if(sv_dashboard_state_has_unread_attention(state, state->auto_focus_task_id)) return false;
        state->auto_focus_task_id = 0U;
        state->last_input_ms = now_ms;
    }
    if((uint32_t)(now_ms - state->last_input_ms) < SV_DASHBOARD_ATTENTION_IDLE_MS) return false;
    uint64_t target = waiting != 0U ? waiting : ready;
    if(target == 0U) return false;
    state->auto_focus_task_id = target;
    state->focus_override_active = true;
    uint8_t index = sv_dashboard_state_task_index(state, target);
    if(state->workspace.task_catalog.count == 0U && index != SV_DASHBOARD_INDEX_NONE) {
        if(state->focus_task_id == target) return false;
        set_focus_index(state, index);
    } else {
        state->return_focus_task_id = target;
        state->pending_focus_task_id = target;
    }
    return true;
}

static bool is_user_action(sv_dashboard_action_kind_t kind)
{
    switch(kind) {
    case SV_DASHBOARD_ACTION_SNAPSHOT_CHANGED:
    case SV_DASHBOARD_ACTION_TICK:
    case SV_DASHBOARD_ACTION_USER_ACTIVITY:
    case SV_DASHBOARD_ACTION_DETAIL_HISTORY_REBASE:
    case SV_DASHBOARD_ACTION_DETAIL_BOUNDS_CHANGED:
    case SV_DASHBOARD_ACTION_DETAIL_INTENT_REJECTED:
        return false;
    default:
        return true;
    }
}

static bool reduce_action(sv_dashboard_state_t *state,
                          const sv_dashboard_action_t *action)
{
    if(state == NULL || action == NULL) return false;
    uint8_t focus = sv_dashboard_state_focus_index(state);
    uint8_t count = sv_app_workspace_count(&state->workspace);

    switch(action->kind) {
    case SV_DASHBOARD_ACTION_TICK:
        return tick_attention(state, action->value.now_ms);
    case SV_DASHBOARD_ACTION_USER_ACTIVITY:
        state->clock_ms = action->value.now_ms;
        state->last_input_ms = action->value.now_ms;
        state->clock_initialized = true;
        return false;
    case SV_DASHBOARD_ACTION_SNAPSHOT_CHANGED:
        return apply_snapshot(state, action->value.workspace);
    case SV_DASHBOARD_ACTION_SET_PAGE:
        return set_page(state, action->value.page);
    case SV_DASHBOARD_ACTION_FOCUS_NEXT:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
           focus == SV_DASHBOARD_INDEX_NONE || focus + 1U >= count) return false;
        set_focus_index(state, (uint8_t)(focus + 1U));
        state->focus_override_active = true;
        state->pending_focus_task_id = 0U;
        return true;
    case SV_DASHBOARD_ACTION_FOCUS_PREV:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
           focus == SV_DASHBOARD_INDEX_NONE || focus == 0U) return false;
        set_focus_index(state, (uint8_t)(focus - 1U));
        state->focus_override_active = true;
        state->pending_focus_task_id = 0U;
        return true;
    case SV_DASHBOARD_ACTION_LIST_UP:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST) return false;
        (void)action->value.viewport_at_top;
        if(focus == SV_DASHBOARD_INDEX_NONE || focus == 0U) return false;
        set_focus_index(state, (uint8_t)(focus - 1U));
        state->focus_override_active = true;
        state->pending_focus_task_id = 0U;
        return true;
    case SV_DASHBOARD_ACTION_FOCUS_SET:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
           action->value.focus_index >= count) return false;
        if(focus == action->value.focus_index) return false;
        set_focus_index(state, action->value.focus_index);
        state->focus_override_active = true;
        state->pending_focus_task_id = 0U;
        return true;
    case SV_DASHBOARD_ACTION_FOCUS_WINDOW_TARGET:
    case SV_DASHBOARD_ACTION_FOCUS_GLOBAL_TARGET:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST ||
           focus == SV_DASHBOARD_INDEX_NONE ||
           action->value.focus_task_id == 0U ||
           action->value.focus_task_id == state->focus_task_id) {
            return false;
        }
        state->pending_focus_task_id = action->value.focus_task_id;
        if(action->kind == SV_DASHBOARD_ACTION_FOCUS_GLOBAL_TARGET) {
            state->return_focus_task_id = action->value.focus_task_id;
        }
        state->focus_override_active = true;
        return true;
    case SV_DASHBOARD_ACTION_OPEN_DETAIL:
        if(sv_dashboard_state_focused_task(state) == NULL) return false;
        return set_page(state, SV_DASHBOARD_CORE_PAGE_DETAIL);
    case SV_DASHBOARD_ACTION_BACK:
        if(state->page == SV_DASHBOARD_CORE_PAGE_DETAIL &&
           state->detail_interaction.host_session_active) {
            /* Left from a Mac session always returns to the same Detail. */
            sv_detail_interaction_set_host_session(
                &state->detail_interaction, false);
            return true;
        }
        if(state->page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
            return set_page(state, SV_DASHBOARD_CORE_PAGE_LIST);
        }
        if(state->page == SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS) {
            state->page = SV_DASHBOARD_CORE_PAGE_LIST;
            return true;
        }
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST) {
            state->page = SV_DASHBOARD_CORE_PAGE_LIST;
            return true;
        }
        return false;
    case SV_DASHBOARD_ACTION_TOKEN_EXPAND:
    case SV_DASHBOARD_ACTION_TOKEN_COLLAPSE:
        if(!state->token_expanded) return false;
        state->token_expanded = false;
        return true;
    case SV_DASHBOARD_ACTION_SCROLL_BY:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST) return false;
        state->scroll_intent = SV_DASHBOARD_SCROLL_BY;
        state->scroll_delta = action->value.scroll_delta;
        ++state->scroll_intent_sequence;
        return true;
    case SV_DASHBOARD_ACTION_SCROLL_TOP:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST) return false;
        state->scroll_intent = SV_DASHBOARD_SCROLL_TOP;
        state->scroll_delta = 0;
        ++state->scroll_intent_sequence;
        return true;
    case SV_DASHBOARD_ACTION_SCROLL_BOTTOM:
        if(state->page != SV_DASHBOARD_CORE_PAGE_LIST) return false;
        state->scroll_intent = SV_DASHBOARD_SCROLL_BOTTOM;
        state->scroll_delta = 0;
        ++state->scroll_intent_sequence;
        return true;
    case SV_DASHBOARD_ACTION_DETAIL_INPUT:
        return reduce_detail_input(state, &action->value.detail_input);
    case SV_DASHBOARD_ACTION_DETAIL_SCROLL_BY:
        return reduce_detail_scroll(state, &action->value.detail_scroll);
    case SV_DASHBOARD_ACTION_DETAIL_HISTORY_REBASE:
        return reduce_detail_history_rebase(
            state, &action->value.detail_scroll);
    case SV_DASHBOARD_ACTION_DETAIL_BOUNDS_CHANGED:
        return reduce_detail_bounds_changed(
            state, &action->value.detail_bounds);
    case SV_DASHBOARD_ACTION_DETAIL_INTENT_REJECTED:
        return reject_detail_intent(
            state, action->value.detail_intent_sequence);
    default:
        return false;
    }
}

bool sv_dashboard_reduce(sv_dashboard_state_t *state,
                         const sv_dashboard_action_t *action)
{
    if(state == NULL || action == NULL) return false;
    if(is_user_action(action->kind)) state->last_input_ms = state->clock_ms;
    if(!reduce_action(state, action)) return false;
    ++state->revision;
    if(state->revision == 0U) state->revision = 1U;
    return true;
}
