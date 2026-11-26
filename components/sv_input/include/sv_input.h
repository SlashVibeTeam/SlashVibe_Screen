#pragma once

#include "sv_input_event.h"
#include "slashvibe_action_input_port.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    slashvibe_action_input_t input;
    uint32_t sample_ms;
    bool has_time; /* A timed sample may legitimately have UINT32_MAX at rollover. */
    bool has_event;
    sv_input_event_t event;
} sv_input_sample_t;

/* Reliable replays succeed without a second enqueue. Failed admission can be retried. */
esp_err_t sv_input_submit_event(const sv_input_event_t *event, bool reliable);
bool sv_input_take_sample(sv_input_sample_t *sample);
void sv_input_reset_reliable(void);
void sv_input_source_lost(uint32_t epoch, uint32_t time_ms);
bool sv_input_event_action(const sv_input_event_t *event, slashvibe_action_input_t *input);

#ifdef __cplusplus
}
#endif
