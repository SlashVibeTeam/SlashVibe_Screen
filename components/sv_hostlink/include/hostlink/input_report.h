#pragma once
#include "sv_input_event.h"

typedef struct {
    uint64_t task;
    uint64_t snapshot;
    uint8_t local_keys; /* Waiting owns these KEY2/KEY3 presses on this task. */
} sv_input_target_t;

typedef struct {
    uint8_t bytes[61];
    uint8_t length;
} sv_input_report_t;

typedef enum {
    SV_OTHER_IDLE, SV_OTHER_LISTENING, SV_OTHER_READY, SV_OTHER_FAILED
} sv_other_phase_t;

typedef struct {
    uint64_t task, waiting, option;
    uint32_t round;       /* Last host-confirmed capture. */
    uint32_t text_round;  /* Capture that produced the preserved draft. */
    sv_other_phase_t phase;
    char text[1025];
} sv_other_update_t;

enum { SV_INPUT_REPORT_CAPACITY = 8 };
typedef struct {
    sv_input_report_t fifo[SV_INPUT_REPORT_CAPACITY];
    unsigned head, count;
    bool bound, known, wait_center;
    sv_input_physical_state_t physical;
    uint8_t scroll;
    sv_input_target_t scroll_target;
    sv_other_update_t other;
    uint32_t next_round;
    uint32_t candidates[SV_INPUT_REPORT_CAPACITY];
    unsigned candidate_count;
    bool other_focused, other_dirty;
} sv_input_reports_t;

void sv_input_reports_bind(sv_input_reports_t *q, bool bound);
void sv_input_reports_cancel_scroll(sv_input_reports_t *q);
/* Returns false when an overflow replaced queued gestures with a fresh baseline. */
bool sv_input_reports_observe(sv_input_reports_t *q, const sv_input_physical_state_t *sample,
                              bool page_known, sv_input_target_t key_target,
                              uint8_t mapped_scroll, sv_input_target_t scroll_target);
bool sv_input_reports_pop(sv_input_reports_t *q, sv_input_report_t *out);
/* The input task records physical state without waiting for USB. A true result
 * routes KEY2/KEY3 to recording, a host session or streaming and suppresses
 * local answers for this sample. */
bool slashvibe_hostlink_observe_input(const sv_input_physical_state_t *sample);
void slashvibe_hostlink_scroll_directions(uint8_t physical_up, uint8_t physical_down);

void sv_input_reports_other_context(sv_input_reports_t *q, uint64_t task, uint64_t waiting,
                                    uint64_t option, bool focused);
void sv_input_reports_other_result(sv_input_reports_t *q, const uint8_t *body, size_t size);
/* TX owner reports a failed physical frame under the input state lock. */
void sv_input_reports_write_failed(sv_input_reports_t *q, const sv_input_report_t *report);
void slashvibe_hostlink_other_context(uint64_t task, uint64_t waiting, uint64_t option, bool focused, uint32_t adopted);
bool slashvibe_hostlink_take_other(sv_other_update_t *update);
