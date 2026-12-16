#include "hostlink/input_report.h"
#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_utf8.h"
#include <string.h>

enum { OTHER_FAILED = 0, OTHER_FINAL_TEXT = 1, OTHER_OPENED = 2 };

static bool target_valid(sv_input_target_t target) { return target.task && target.snapshot; }

static void append_target(sv_input_report_t *r, sv_input_target_t target)
{
    slashvibe_hostlink_write_le64(r->bytes + r->length, target.task);
    slashvibe_hostlink_write_le64(r->bytes + r->length + 8, target.snapshot);
    r->length += 16;
}

static void invalidate_other(sv_input_reports_t *q)
{
    q->candidate_count = 0;
    if(q->other.phase == SV_OTHER_LISTENING) {
        q->other.phase = SV_OTHER_FAILED;
        q->other_dirty = true;
    }
}

void sv_input_reports_other_context(sv_input_reports_t *q, uint64_t task, uint64_t waiting,
                                    uint64_t option, bool focused)
{
    if(task != q->other.task || waiting != q->other.waiting || option != q->other.option) {
        q->candidate_count = 0;
        q->other.text_round = 0;
        q->other.task = task;
        q->other.waiting = waiting;
        q->other.option = option;
        q->other.phase = SV_OTHER_IDLE;
        q->other.round = 0;
        q->other.text[0] = 0;
        q->other_dirty = false;
    }
    q->other_focused = focused && task && waiting && option;
}

static void resolve_candidate(sv_input_reports_t *q, uint32_t round, bool opened)
{
    for (unsigned i = 0; i < q->candidate_count; ++i) {
        if (q->candidates[i] != round) {
            continue;
        }
        /* A failed second press cannot retire the original pending or active recording. */
        unsigned first = opened ? 0 : i;
        unsigned remaining = q->candidate_count - i - 1;
        memmove(q->candidates + first, q->candidates + i + 1,
                remaining * sizeof(q->candidates[0]));
        q->candidate_count = first + remaining;
        if (!opened && (q->candidate_count || q->other.phase == SV_OTHER_LISTENING)) {
            return;
        }
        if (opened) {
            q->other.round = round;
        }
        q->other.phase = opened ? SV_OTHER_LISTENING : SV_OTHER_FAILED;
        q->other_dirty = true;
        return;
    }
}

void sv_input_reports_write_failed(sv_input_reports_t *q, const sv_input_report_t *report)
{
    if (report->length >= 45 && (report->bytes[1] & 8U)) {
        uint32_t round = slashvibe_hostlink_read_le32(report->bytes + report->length - 4);
        resolve_candidate(q, round, false);
    }
}

void sv_input_reports_other_result(sv_input_reports_t *q, const uint8_t *body, size_t size)
{
    if(!body || size < 30 || body[0] != 0x29 ||
       !q->bound || !q->other.task ||
       q->other.task != slashvibe_hostlink_read_le64(body + 1) ||
       q->other.waiting != slashvibe_hostlink_read_le64(body + 9) ||
       q->other.option != slashvibe_hostlink_read_le64(body + 17)) return;
    uint32_t round = slashvibe_hostlink_read_le32(body + 25);
    bool active = q->other.phase == SV_OTHER_LISTENING && round == q->other.round;
    if (size == 30 && (body[29] == OTHER_OPENED || (!active && body[29] == OTHER_FAILED))) {
        resolve_candidate(q, round, body[29] == OTHER_OPENED);
        return;
    }
    if (!active) {
        return;
    }
    if(body[29] != OTHER_FINAL_TEXT && !(body[29] == OTHER_FAILED && size == 30)) return;
    size_t length = size - 30;
    bool valid = body[29] == OTHER_FINAL_TEXT && length < sizeof(q->other.text) && sv_utf8_has_text(body+30, length);
    if(valid) {
        memcpy(q->other.text, body + 30, length);
        q->other.text[length] = 0;
        q->other.text_round = round;
    }
    q->other.phase = valid ? SV_OTHER_READY : SV_OTHER_FAILED;
    q->other_dirty = true;
}

/* Offering a binding never changes the active dictation or the adopted draft. */
static void append_other_candidate(sv_input_reports_t *q, sv_input_report_t *r)
{
    if(!++q->next_round) ++q->next_round;
    if(q->candidate_count == SV_INPUT_REPORT_CAPACITY) {
        --q->candidate_count;
        memmove(q->candidates, q->candidates + 1, q->candidate_count * sizeof(q->candidates[0]));
    }
    q->candidates[q->candidate_count++] = q->next_round;
    r->bytes[1] |= 8;
    slashvibe_hostlink_write_le64(r->bytes + r->length, q->other.waiting);
    slashvibe_hostlink_write_le64(r->bytes + r->length + 8, q->other.option);
    slashvibe_hostlink_write_le32(r->bytes + r->length + 16, q->next_round);
    r->length += 20;
}

static void enqueue(sv_input_reports_t *q, sv_input_sample_kind_t kind, bool known,
                    uint8_t pressed, sv_input_target_t target)
{
    sv_input_report_t *r = &q->fifo[(q->head + q->count++) % SV_INPUT_REPORT_CAPACITY];
    uint8_t targeted = target_valid(target) ? pressed & (1U | (target.local_keys & 6U)) : 0;
    r->length = 9;
    r->bytes[0] = SLASHVIBE_HOSTLINK_OPCODE_INPUT_EVENT_PUSH;
    r->bytes[1] = kind | (known && kind == SV_INPUT_CHANGE ? 4u : 0u);
    r->bytes[2] = q->physical.keys | (q->physical.direction << 4);
    r->bytes[3] = pressed | (targeted << 4);
    r->bytes[4] = kind == SV_INPUT_CHANGE ? q->scroll : 0;
    slashvibe_hostlink_write_le32(r->bytes + 5, q->physical.time_ms);
    if(targeted) append_target(r, target);
    if(r->bytes[4]) append_target(r, q->scroll_target);
    if((targeted & 1U) && q->other_focused && q->other.task == target.task)
        append_other_candidate(q, r);
}

void sv_input_reports_cancel_scroll(sv_input_reports_t *q)
{
    q->scroll = 0;
    q->scroll_target = (sv_input_target_t){0};
    q->wait_center = q->physical.direction != SV_INPUT_JOYSTICK_CENTER;
}

void sv_input_reports_bind(sv_input_reports_t *q, bool bound)
{
    q->head = q->count = 0;
    q->bound = bound;
    q->candidate_count = 0;
    q->other.text_round = 0;
    if(q->other.task) {
        q->other.phase = SV_OTHER_IDLE;
        q->other.round = 0;
        q->other_dirty = true;
    }
    sv_input_reports_cancel_scroll(q);
    if(bound && q->known) enqueue(q, SV_INPUT_BASELINE, false, 0, (sv_input_target_t){0});
}

bool sv_input_reports_observe(sv_input_reports_t *q, const sv_input_physical_state_t *s,
                              bool page_known, sv_input_target_t key_target,
                              uint8_t mapped_scroll, sv_input_target_t scroll_target)
{
    if(s->kind == SV_INPUT_SOURCE_LOST) {
        if(!q->known) return true;
        invalidate_other(q);
        q->known = false;
        q->physical = (sv_input_physical_state_t){.time_ms = s->time_ms};
        q->head = q->count = 0;
        sv_input_reports_cancel_scroll(q);
        if(q->bound) enqueue(q, SV_INPUT_SOURCE_LOST, false, 0, (sv_input_target_t){0});
        return true;
    }
    bool changed = !q->known || q->physical.keys != s->keys || q->physical.direction != s->direction;
    bool direction_changed = s->direction != q->physical.direction;
    if(!q->known && q->bound && s->kind == SV_INPUT_CHANGE && q->count < SV_INPUT_REPORT_CAPACITY) {
        /* A decoded DOWN/direction edge starts from the neutral origin. A
         * complete first observation instead supplies its own baseline. */
        q->physical = (sv_input_physical_state_t){.time_ms = s->time_ms};
        enqueue(q, SV_INPUT_BASELINE, false, 0, (sv_input_target_t){0});
    }
    q->known = true;
    q->physical = *s;
    if(!q->bound) return true;
    if(!changed && s->kind == SV_INPUT_CHANGE) return true;
    bool overflow = q->count == SV_INPUT_REPORT_CAPACITY;
    if(overflow) q->head = q->count = 0;
    if(s->kind == SV_INPUT_BASELINE || overflow) {
        invalidate_other(q);
        sv_input_reports_cancel_scroll(q);
        enqueue(q, SV_INPUT_BASELINE, false, 0, (sv_input_target_t){0});
        return !overflow;
    }
    if(!s->direction) q->wait_center = false;
    if(direction_changed) {
        q->scroll = !q->wait_center && target_valid(scroll_target) ? mapped_scroll : 0;
        q->scroll_target = scroll_target;
    }
    enqueue(q, SV_INPUT_CHANGE, page_known, s->pressed, key_target);
    return true;
}

bool sv_input_reports_pop(sv_input_reports_t *q, sv_input_report_t *out)
{
    if(!q->count) return false;
    *out = q->fifo[q->head];
    q->head = (q->head + 1) % SV_INPUT_REPORT_CAPACITY;
    --q->count;
    return true;
}
