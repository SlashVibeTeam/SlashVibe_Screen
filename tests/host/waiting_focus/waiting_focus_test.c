/* First-option focus of a Waiting question, through the Dashboard reducer. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "slashvibe_dashboard_action.h"
#include "slashvibe_dashboard_state.h"

static sv_dashboard_state_t s_state;
static sv_app_workspace_t s_workspace;

static bool reduce(sv_dashboard_action_t action)
{
    return sv_dashboard_reduce(&s_state, &action);
}

static void publish(uint64_t waiting_id, sv_host_task_state_t task_state)
{
    s_workspace.connection = SV_APP_CONNECTION_READY;
    s_workspace.has_tasks = true;
    s_workspace.count = 1U;
    ++s_workspace.sequence;
    sv_host_task_t *task = &s_workspace.tasks[0];
    *task = (sv_host_task_t) {
        .task_id = 7U, .sequence = s_workspace.sequence, .state = task_state,
    };
    if(waiting_id != 0U) {
        task->waiting = (sv_host_waiting_t) {
            .has_waiting = true,
            .waiting_id = waiting_id,
            .question_type = 1U,
            .right_action = 3U,
            .question = "Which one?",
            .option_count = 2U,
            .options = {
                {.option_id = 1U, .kind = SV_HOST_WAITING_OPTION_NORMAL, .label = "A"},
                {.option_id = 2U, .kind = SV_HOST_WAITING_OPTION_NORMAL, .label = "B"},
            },
        };
    }
    assert(reduce(sv_dashboard_action_snapshot(&s_workspace)));
}

static void elapse(uint32_t ms)
{
    (void)reduce((sv_dashboard_action_t) {
        .kind = SV_DASHBOARD_ACTION_USER_ACTIVITY,
        .value.now_ms = s_state.clock_ms + ms,
    });
}

static void open_question(uint64_t waiting_id, sv_host_task_state_t task_state)
{
    memset(&s_workspace, 0, sizeof(s_workspace));
    sv_dashboard_state_init(&s_state, SV_APP_CONNECTION_DISCONNECTED);
    publish(waiting_id, task_state);
    assert(reduce(sv_dashboard_action_simple(SV_DASHBOARD_ACTION_OPEN_DETAIL)));
    assert(s_state.page == SV_DASHBOARD_CORE_PAGE_DETAIL);
}

/* The options start at entry_y; the whole first row shows from visible_y. */
static sv_detail_interaction_bounds_t bounds(uint64_t waiting_id, int32_t entry_y,
                                             int32_t visible_y)
{
    return (sv_detail_interaction_bounds_t) {
        .document_enabled = true,
        .main_scroll_max = 600,
        .question_scroll_max = entry_y,
        .document_scroll_max = 600,
        .document_waiting_options_start = entry_y,
        .document_waiting_option_step = 60,
        .document_waiting_options = {.count = 2U, .offsets = {0, 60}},
        .document_waiting_id = waiting_id,
        .document_waiting_first_visible_y = visible_y,
    };
}

static bool focused(uint8_t index)
{
    return s_state.detail_interaction.waiting_focus == SV_DETAIL_WAITING_OPTIONS &&
           s_state.detail_interaction.selected_option_index == index;
}

static bool on_question(void)
{
    return s_state.detail_interaction.waiting_focus == SV_DETAIL_WAITING_QUESTION;
}

static void visible_first_option_takes_focus(void)
{
    const sv_detail_interaction_bounds_t shown = bounds(11U, 40, -20);
    open_question(11U, SV_HOST_TASK_INPUT);
    assert(on_question());
    assert(sv_detail_interaction_awaits_question_bounds(&s_state.detail_interaction));
    assert(reduce(sv_dashboard_action_detail_bounds_changed(shown)));
    assert(focused(0U) && s_state.detail_interaction.document_scroll_y == 0);
    assert(!sv_detail_interaction_awaits_question_bounds(&s_state.detail_interaction));

    /* Up leaves the options, and neither bounds nor a refresh takes it back. */
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_UP, shown)));
    assert(on_question());
    assert(!reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, shown)));
    (void)reduce(sv_dashboard_action_detail_bounds_changed(shown));
    publish(11U, SV_HOST_TASK_INPUT);
    (void)reduce(sv_dashboard_action_detail_bounds_changed(shown));
    assert(on_question());

    /* The user's row survives a refresh of the same question. */
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_DOWN, shown)));
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_DOWN, shown)));
    assert(focused(1U));
    publish(11U, SV_HOST_TASK_INPUT);
    (void)reduce(sv_dashboard_action_detail_bounds_changed(shown));
    assert(focused(1U));
}

static void stale_geometry_does_not_focus_next_question(void)
{
    open_question(11U, SV_HOST_TASK_INPUT);
    assert(reduce(sv_dashboard_action_detail_bounds_changed(bounds(11U, 40, -20))));
    assert(focused(0U));
    publish(12U, SV_HOST_TASK_INPUT);
    (void)reduce(sv_dashboard_action_detail_bounds_changed(bounds(11U, 40, -20)));
    assert(on_question());
    assert(sv_detail_interaction_awaits_question_bounds(&s_state.detail_interaction));
    assert(reduce(sv_dashboard_action_detail_bounds_changed(bounds(12U, 40, -20))));
    assert(focused(0U));
}

static void hidden_first_option_waits(void)
{
    const sv_detail_interaction_bounds_t below = bounds(11U, 200, 130);
    open_question(11U, SV_HOST_TASK_INPUT);
    assert(reduce(sv_dashboard_action_detail_bounds_changed(below)));
    assert(on_question());
    assert(!reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, below)));
    assert(reduce(sv_dashboard_action_detail_scroll(129, below)));
    assert(on_question());
    assert(reduce(sv_dashboard_action_detail_scroll(1, below)));
    assert(focused(0U) && s_state.detail_interaction.document_scroll_y == 130);
    /* A held joystick stops here instead of running through the options. */
    assert(!reduce(sv_dashboard_action_detail_scroll(10, below)));

    /* A row taller than the viewport takes the focus where the options start. */
    const sv_detail_interaction_bounds_t tall = bounds(11U, 200, 400);
    open_question(11U, SV_HOST_TASK_INPUT);
    assert(reduce(sv_dashboard_action_detail_bounds_changed(tall)));
    assert(reduce(sv_dashboard_action_detail_scroll(199, tall)));
    assert(on_question());
    assert(reduce(sv_dashboard_action_detail_scroll(1, tall)));
    assert(focused(0U));
}

static void approval_needs_a_move_down(void)
{
    const sv_detail_interaction_bounds_t shown = bounds(11U, 0, -20);
    open_question(11U, SV_HOST_TASK_APPROVE);
    (void)reduce(sv_dashboard_action_detail_bounds_changed(shown));
    assert(on_question());
    assert(!sv_detail_interaction_awaits_question_bounds(&s_state.detail_interaction));
    assert(!reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, shown)));
    assert(!s_state.waiting_submission.pending);
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_DOWN, shown)));
    assert(focused(0U));
}

static void input_cannot_use_an_unseen_focus(void)
{
    const sv_detail_interaction_bounds_t shown = bounds(11U, 40, -20);
    static const sv_detail_input_t inputs[] = {
        SV_DETAIL_INPUT_ENTER, SV_DETAIL_INPUT_DOWN, SV_DETAIL_INPUT_UP,
    };
    for(size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        open_question(11U, SV_HOST_TASK_INPUT);
        assert(reduce(sv_dashboard_action_detail_input(inputs[i], shown)));
        assert(focused(0U) && !s_state.waiting_submission.pending);
        assert(s_state.detail_intent.kind == SV_DASHBOARD_DETAIL_INTENT_NONE);
    }
    elapse(300U);
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, shown)));
    assert(s_state.detail_intent.kind == SV_DASHBOARD_DETAIL_INTENT_SUBMIT_WAITING_OPTION);
    assert(s_state.detail_intent.option_id == 1U);
}

/* The Mac answered question 11 while the user was pressing KEY2 for it. */
static void late_key_does_not_answer_the_replacement(void)
{
    const sv_detail_interaction_bounds_t next = bounds(12U, 40, -20);
    static const uint32_t clocks[] = {1000U, UINT32_MAX - 299U, UINT32_MAX - 100U};
    for(size_t i = 0; i < sizeof(clocks) / sizeof(clocks[0]); ++i) {
        open_question(11U, SV_HOST_TASK_INPUT);
        elapse(clocks[i]);
        assert(reduce(sv_dashboard_action_detail_bounds_changed(bounds(11U, 40, -20))));
        publish(12U, SV_HOST_TASK_INPUT);
        assert(reduce(sv_dashboard_action_detail_bounds_changed(next)));
        assert(focused(0U));
        elapse(299U);
        assert(!reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, next)));
        assert(!s_state.waiting_submission.pending);
        elapse(2U);
        assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, next)));
        assert(s_state.waiting_submission.pending);
    }

    /* A move is a choice about the new question, so KEY2 answers at once. */
    open_question(12U, SV_HOST_TASK_INPUT);
    assert(reduce(sv_dashboard_action_detail_bounds_changed(next)));
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_DOWN, next)));
    assert(reduce(sv_dashboard_action_detail_input(SV_DETAIL_INPUT_ENTER, next)));
    assert(s_state.detail_intent.option_id == 2U);
}

int main(void)
{
    visible_first_option_takes_focus();
    stale_geometry_does_not_focus_next_question();
    hidden_first_option_waits();
    approval_needs_a_move_down();
    input_cannot_use_an_unseen_focus();
    late_key_does_not_answer_the_replacement();
    puts("waiting_focus: PASS");
    return 0;
}
