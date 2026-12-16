#include "hostlink/input_report.h"
#include "interaction_queue.h"
#include "recording_state.h"
#include "slashvibe_hostlink_task_state.h"
#include "sv_ctl1_session.h"
#include "sv_hostlink_fragments.h"
#include "vectors.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_hello(void)
{
    char out[256];
    sv_ctl1_value_t args = {"{}", 2};
    sv_ctl1_device_t device = {.mode = "application", .board = "V6", .firmware = "test"};
    assert(!sv_ctl1_hello(&device, args, out, sizeof(out)));
    assert(!strcmp(out, "{\"mode\":\"application\",\"board\":\"V6\",\"fw\":\"test\","
                       "\"max_line\":1024,\"max_reads\":1,\"max_actions\":1}"));
    assert(sv_ctl1_hello(&device, args, out, 16));
}

static void apply(sv_task_pool_t *pool, const uint8_t *wire, size_t size, uint64_t sequence)
{
    sv_hostlink_message_t msg = {.data = wire, .size = size, .sequence = sequence};
    slashvibe_task_state_result_t result;
    assert(sv_hostlink_verify_snapshot(&msg) == SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK);
    assert(sv_task_state_apply_v6(wire, size, sequence, 10, pool, &result));
    assert(pool->digest == slashvibe_hostlink_read_le32(wire + 18));
}

static void reject_delta(sv_task_pool_t *pool, uint8_t *wire, size_t size, uint8_t rejection)
{
    slashvibe_hostlink_write_le32(wire + size - 4, slashvibe_hostlink_crc32_reflected(wire, size - 4));
    slashvibe_task_state_result_t result;
    assert(!sv_task_state_apply_v6(wire, size, 104, 10, pool, &result));
    assert(result.nack_code == rejection);
    assert(pool->revision == 1 && pool->digest == slashvibe_hostlink_read_le32(wire_full + 18));
}

static void test_waiting_group(void)
{
    static slashvibe_cards_state_t cards;
    static slashvibe_card_state_t selected;
    sv_task_pool_t pool;
    assert(sv_task_pool_init(&pool, 2));
    apply(&pool, wire_full, sizeof(wire_full), 103);
    slashvibe_hostlink_task_state_project(&pool, 103, 10, &selected, &cards);
    const slashvibe_waiting_state_t *w = &selected.waiting;
    assert(w->can_go_back && w->can_skip && w->can_open_host_session);
    assert(!w->completing_on_mac && w->question_index == 2 && w->question_total == 3);
    assert(w->waiting_id == 501 && w->option_count == 3 && w->options[2].option_id == 13);
    assert(w->options[2].kind == SLASHVIBE_WAITING_OPTION_OTHER);
    assert(memcmp(wire_full + sizeof(wire_full) - 4 - 26 - sizeof(wire_field9),
                  wire_field9, sizeof(wire_field9)) == 0);

    uint8_t delta[sizeof(wire_delta_completing)];
    const size_t controls = sizeof(delta) - 4 - sizeof(wire_field9);
    assert(memcmp(wire_delta_completing + controls - sizeof(wire_field8),
                  wire_field8, sizeof(wire_field8)) == 0);
    /* Bad version, reserved flags, zero index, index > total, malformed length. */
    const uint8_t invalid[][2] = {{3, 2}, {4, 8}, {5, 0}, {5, 4}, {1, 5}};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        memcpy(delta, wire_delta_completing, sizeof(delta));
        delta[controls + invalid[i][0]] = invalid[i][1];
        reject_delta(&pool, delta, sizeof(delta), SLASHVIBE_HOSTLINK_NACK_INVALID_TASK_TRANSACTION);
    }
    memcpy(delta, wire_delta_completing, sizeof(delta));
    delta[controls + 4] ^= 1;
    reject_delta(&pool, delta, sizeof(delta), SLASHVIBE_HOSTLINK_NACK_STATE_DIGEST_MISMATCH);
    /* A delta cannot bind an extension to an inherited question. */
    memcpy(delta, wire_delta_completing, sizeof(delta));
    memmove(delta + controls - sizeof(wire_field8), delta + controls, sizeof(wire_field9));
    slashvibe_hostlink_write_le32(delta + 23, 12 + sizeof(wire_field9));
    reject_delta(&pool, delta, sizeof(delta) - sizeof(wire_field8),
                 SLASHVIBE_HOSTLINK_NACK_INVALID_TASK_TRANSACTION);

    apply(&pool, wire_delta_completing, sizeof(wire_delta_completing), 104);
    slashvibe_hostlink_task_state_project(&pool, 104, 11, &selected, &cards);
    assert(w->question_total == 3 && w->completing_on_mac && !w->can_skip && w->can_open_host_session);
    apply(&pool, wire_delta_clear, sizeof(wire_delta_clear), 105);
    slashvibe_hostlink_task_state_project(&pool, 105, 12, &selected, &cards);
    assert(!w->has_waiting && !w->question_total && !w->completing_on_mac && !w->question_index);
    sv_task_pool_reset(&pool);
    apply(&pool, wire_legacy_full, sizeof(wire_legacy_full), 103);
    slashvibe_hostlink_task_state_project(&pool, 103, 13, &selected, &cards);
    assert(w->has_waiting && !w->question_total && !w->can_skip && !w->can_open_host_session);
    assert(w->can_go_back && w->right_action == 1);
    sv_task_pool_deinit(&pool);
}

static void test_actions(void)
{
    slashvibe_hostlink_interaction_action_t action = {
        .task_id = 2, .snapshot_sequence = 103, .waiting_id = 501, .sequence = 7,
    };
    const struct {
        slashvibe_interaction_action_kind_t kind;
        uint8_t choices;
        uint32_t round;
        const uint8_t *bytes;
        size_t length;
    } cases[] = {
        {SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION, 3, 0, wire_submit, sizeof(wire_submit)},
        {SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION, 5, 9, wire_submit_other,
         sizeof(wire_submit_other)},
        {SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION, 0, 0, wire_open, sizeof(wire_open)},
        {SLASHVIBE_INTERACTION_ACTION_PREVIOUS_QUESTION, 0, 0, wire_previous, sizeof(wire_previous)},
        {SLASHVIBE_INTERACTION_ACTION_SKIP_QUESTION, 0, 0, wire_skip, sizeof(wire_skip)},
    };
    uint8_t bytes[SLASHVIBE_HOSTLINK_INTERACTION_ACTION_PAYLOAD_SIZE];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        action.action = cases[i].kind;
        action.choices = cases[i].choices;
        action.dictation_round = cases[i].round;
        size_t size = slashvibe_hostlink_interaction_action_encode_payload(&action, bytes, sizeof(bytes));
        assert(size == cases[i].length && !memcmp(bytes, cases[i].bytes, size));
        assert(!slashvibe_hostlink_interaction_action_encode_payload(&action, bytes, size - 1));
    }
    action.choices = 1;
    assert(!slashvibe_hostlink_interaction_action_encode_payload(&action, bytes, sizeof(bytes)));
    action.choices = 0;
    action.waiting_id = 0;
    assert(!slashvibe_hostlink_interaction_action_encode_payload(&action, bytes, sizeof(bytes)));
}

static void test_queue(void)
{
    sv_interaction_queue_t queue = {0};
    sv_pending_interaction_t item;
    assert(sv_interaction_admit(&queue, wire_skip, sizeof(wire_skip), 1));
    assert(sv_interaction_pop(&queue, &item));
    uint8_t result[sizeof(wire_skip_failed)];
    memcpy(result, wire_skip_failed, sizeof(result));
    result[2]++;
    sv_interaction_result(&queue, result, sizeof(result));
    assert(!queue.selection.failed);
    sv_interaction_result(&queue, wire_skip_failed, sizeof(wire_skip_failed));
    assert(queue.selection.failed && !queue.selection.missing_round && !queue.selection.unconfirmed);
    assert(!sv_interaction_pop(&queue, &item));
    assert(sv_interaction_admit(&queue, wire_submit, sizeof(wire_submit), 1));
    sv_interaction_write_failed(&queue, &item);
    assert(!queue.selection.failed);
    assert(sv_interaction_pop(&queue, &item));
    sv_interaction_write_failed(&queue, &item);
    assert(queue.selection.failed && queue.selection.unconfirmed && !queue.count);

    assert(sv_interaction_admit(&queue, wire_submit_other, sizeof(wire_submit_other), 1));
    assert(sv_interaction_pop(&queue, &item));
    result[1] = SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION;
    result[2] = 7;
    result[14] = 2;
    sv_interaction_result(&queue, result, sizeof(result));
    assert(queue.selection.failed && queue.selection.missing_round);
    assert(queue.selection.dictation_round == 9);

    assert(sv_interaction_admit(&queue, wire_open, sizeof(wire_open), 1));
    assert(sv_interaction_admit(&queue, wire_previous, sizeof(wire_previous), 1));
    sv_interaction_cancel(&queue, &queue.open);
    result[1] = SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION;
    result[2] = 7;
    result[14] = 1;
    sv_interaction_result(&queue, result, sizeof(result));
    assert(!queue.open.taken && queue.count == 1);
    assert(sv_interaction_pop(&queue, &item) && !memcmp(item.payload, wire_previous, item.length));
    assert(sv_interaction_admit(&queue, wire_open, sizeof(wire_open), 1));
    assert(sv_interaction_pop(&queue, &item));
    sv_interaction_result(&queue, result, sizeof(result));
    sv_interaction_write_failed(&queue, &item);
    assert(sv_interaction_open_status(&queue, 2, 7) == SV_HOST_OPEN_TAKEN);
    sv_interaction_cancel(&queue, &queue.open);
    assert(!queue.open.taken);
    assert(sv_interaction_admit(&queue, wire_open, sizeof(wire_open), 1));
    assert(sv_interaction_pop(&queue, &item));
    sv_interaction_write_failed(&queue, &item);
    sv_interaction_result(&queue, result, sizeof(result));
    assert(sv_interaction_open_status(&queue, 2, 7) == SV_HOST_OPEN_UNCONFIRMED);
    assert(sv_interaction_open_status(&queue, 2, 8) == SV_HOST_OPEN_PENDING);
    assert(sv_interaction_open_status(&queue, 3, 7) == SV_HOST_OPEN_PENDING);
    /* Reading status must preserve the RETURN identity. A late handoff must not resume scrolling. */
    assert(queue.open.task == 2 && queue.open.sequence == 7 && !queue.open.taken);
    sv_interaction_cancel(&queue, &queue.open);
    sv_interaction_result(&queue, result, sizeof(result));
    assert(!queue.open.taken);
    assert(sv_interaction_admit(&queue, wire_open, sizeof(wire_open), 1));
    assert(sv_interaction_pop(&queue, &item));
    result[14] = 0;
    sv_interaction_result(&queue, result, sizeof(result));
    assert(sv_interaction_open_status(&queue, 2, 7) == SV_HOST_OPEN_REJECTED);
}

static void test_submission_timeout_during_open(void)
{
    sv_interaction_queue_t queue = {0};
    sv_pending_interaction_t item;
    uint8_t open[sizeof(wire_open)];
    memcpy(open, wire_open, sizeof(open));
    slashvibe_hostlink_write_le32(open + 2, 8);
    assert(sv_interaction_admit(&queue, wire_submit, sizeof(wire_submit), 1));
    assert(sv_interaction_admit(&queue, open, sizeof(open), 1));
    /* An expired submission must not prevent the next queued OPEN from being sent. */
    sv_interaction_cancel(&queue, &queue.selection);
    assert(!queue.selection.sequence && queue.count == 1);
    assert(sv_interaction_pop(&queue, &item) && !memcmp(item.payload, open, sizeof(open)));
    assert(sv_interaction_open_status(&queue, 2, 8) == SV_HOST_OPEN_PENDING);

    /* A timeout after sending a submission must not end a separate active OPEN. */
    sv_interaction_cancel(&queue, &queue.open);
    assert(sv_interaction_admit(&queue, wire_submit, sizeof(wire_submit), 1));
    assert(sv_interaction_pop(&queue, &item));
    assert(sv_interaction_admit(&queue, open, sizeof(open), 1));
    assert(sv_interaction_pop(&queue, &item));
    uint8_t taken[15] = {0x28, SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION};
    slashvibe_hostlink_write_le32(taken + 2, 8);
    slashvibe_hostlink_write_le64(taken + 6, 2);
    taken[14] = 1;
    sv_interaction_result(&queue, taken, sizeof(taken));
    sv_interaction_cancel(&queue, &queue.selection);
    assert(!queue.selection.sequence && !queue.count);
    assert(sv_interaction_open_status(&queue, 2, 8) == SV_HOST_OPEN_TAKEN);
}

static sv_input_report_t sample(sv_input_reports_t *reports, uint8_t keys, uint8_t local)
{
    sv_input_physical_state_t input = {
        .kind = SV_INPUT_CHANGE, .keys = keys, .time_ms = 1234,
        .pressed = keys & ~reports->physical.keys,
    };
    sv_input_target_t target = {.task = 2, .snapshot = 103, .local_keys = local};
    sv_input_report_t report;
    assert(sv_input_reports_observe(reports, &input, true, target, 0, (sv_input_target_t){0}));
    assert(sv_input_reports_pop(reports, &report));
    return report;
}

static void other_result(sv_input_reports_t *reports, uint32_t round, uint8_t status)
{
    uint8_t body[31] = {0x29};
    slashvibe_hostlink_write_le64(body + 1, 2);
    slashvibe_hostlink_write_le64(body + 9, 501);
    slashvibe_hostlink_write_le64(body + 17, 13);
    slashvibe_hostlink_write_le32(body + 25, round);
    body[29] = status;
    body[30] = 'A';
    sv_input_reports_other_result(reports, body, status == 1 ? 31 : 30);
}

static void test_input(void)
{
    sv_input_reports_t reports = {.known = true};
    sv_input_reports_bind(&reports, true);
    sv_input_report_t report;
    assert(sv_input_reports_pop(&reports, &report) && report.length == 9);
    sv_input_reports_other_context(&reports, 2, 501, 13, true);
    report = sample(&reports, 2, 6);
    assert(report.length == sizeof(wire_key2) && !memcmp(report.bytes, wire_key2, report.length));
    report = sample(&reports, 4, 6);
    assert(report.length == sizeof(wire_key3) && !memcmp(report.bytes, wire_key3, report.length));
    report = sample(&reports, 2, 0);
    assert(report.length == 9 && report.bytes[3] == 2);
    report = sample(&reports, 8, 6);
    assert(report.length == 9 && report.bytes[3] == 8 && !reports.candidate_count);
    report = sample(&reports, 7, 6);
    assert(report.length == 45 && report.bytes[3] == 0x77 && reports.candidate_count == 1);
    uint32_t first = slashvibe_hostlink_read_le32(report.bytes + 41);
    other_result(&reports, first, 0);
    assert(reports.other.phase == SV_OTHER_FAILED && reports.other_dirty && !reports.candidate_count);
    other_result(&reports, first, 2);
    assert(reports.other.phase == SV_OTHER_FAILED);

    sample(&reports, 0, 6);
    report = sample(&reports, 1, 6);
    uint32_t active = slashvibe_hostlink_read_le32(report.bytes + 41);
    sample(&reports, 0, 0);
    report = sample(&reports, 1, 0);
    uint32_t stop = slashvibe_hostlink_read_le32(report.bytes + 41);
    assert(active && stop != active);
    other_result(&reports, active, 2);
    other_result(&reports, stop, 0);
    assert(reports.other.phase == SV_OTHER_LISTENING && reports.other.round == active);
    other_result(&reports, active, 1);
    assert(reports.other.phase == SV_OTHER_READY && reports.other.text_round == active);
    sample(&reports, 0, 6);
    report = sample(&reports, 1, 6);
    sv_input_reports_write_failed(&reports, &report);
    assert(reports.other.phase == SV_OTHER_FAILED && reports.other.text_round == active);
    assert(!strcmp(reports.other.text, "A"));
}

static void test_second_press_fails_before_open(void)
{
    sv_input_reports_t reports = {.known = true, .bound = true};
    sv_input_reports_other_context(&reports, 2, 501, 13, true);
    sv_input_report_t first = sample(&reports, 1, 6);
    uint32_t pending = slashvibe_hostlink_read_le32(first.bytes + 41);
    sample(&reports, 0, 6);
    sv_input_report_t second = sample(&reports, 1, 6);
    sv_input_reports_write_failed(&reports, &second);
    assert(reports.candidate_count == 1 && reports.candidates[0] == pending);
    assert(!reports.other_dirty && reports.other.phase == SV_OTHER_IDLE);
    other_result(&reports, pending, 2);
    assert(reports.other.phase == SV_OTHER_LISTENING && reports.other.round == pending);
    other_result(&reports, pending, 1);
    assert(reports.other.phase == SV_OTHER_READY && reports.other.text_round == pending);
}

static void test_handoff_center(void)
{
    sv_input_reports_t reports = {.known = true, .bound = true};
    sv_input_report_t report;
    sv_input_target_t target = {.task = 2, .snapshot = 103};
    reports.physical.direction = SV_INPUT_JOYSTICK_RIGHT;
    sv_input_reports_cancel_scroll(&reports);
    sv_input_physical_state_t state = {.kind = SV_INPUT_CHANGE, .direction = SV_INPUT_JOYSTICK_UP};
    assert(sv_input_reports_observe(&reports, &state, true, target, 1, target));
    assert(sv_input_reports_pop(&reports, &report));
    assert(report.bytes[4] == 0 && report.length == 9);
    state.direction = SV_INPUT_JOYSTICK_CENTER;
    assert(sv_input_reports_observe(&reports, &state, true, target, 0, target));
    assert(sv_input_reports_pop(&reports, &report) && report.bytes[4] == 0);
    state.direction = SV_INPUT_JOYSTICK_UP;
    assert(sv_input_reports_observe(&reports, &state, true, target, 1, target));
    assert(sv_input_reports_pop(&reports, &report));
    assert(report.bytes[4] == 1 && report.length == 25);
}

static void test_recording_round(void)
{
    sv_recording_state_t recording = {0};
    uint8_t body[] = {0x2a, 1, 1, 5, 0, 0, 0};
    uint32_t round;
    bool started;
    assert(sv_recording_accept(&recording, body, sizeof(body), &round, &started));
    assert(recording.active && started && round == 5);
    body[2] = 2;
    body[3] = 4;
    assert(!sv_recording_accept(&recording, body, sizeof(body), &round, &started));
    assert(recording.active);
    body[3] = 5;
    assert(sv_recording_accept(&recording, body, sizeof(body), &round, &started));
    assert(!recording.active && !started);
}

int main(void)
{
    test_hello();
    test_waiting_group();
    test_actions();
    test_queue();
    test_submission_timeout_during_open();
    test_input();
    test_second_press_fails_before_open();
    test_handoff_center();
    test_recording_round();
    puts("Waiting protocol: hello, snapshots, actions, cancellation, input and Other passed");
    return 0;
}
