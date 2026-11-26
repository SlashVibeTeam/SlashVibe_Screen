#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "slashvibe_action_input.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t submitted;
    uint32_t consumed;
    uint32_t rejected_not_ready;
    uint32_t rejected_full;
    uint32_t discarded_stale;
    uint32_t reset_count;
    uint32_t rejected_host_asleep;
    uint32_t host_display_barriers;
    uint32_t depth;
    slashvibe_action_input_t last_submitted;
    slashvibe_action_input_t last_consumed;
    bool ui_ready;
} slashvibe_action_input_port_snapshot_t;

esp_err_t slashvibe_action_input_port_start(void);
void slashvibe_action_input_port_set_ui_ready(bool ready);
void slashvibe_action_input_port_set_host_display_asleep(bool asleep);
void slashvibe_action_input_port_set_host_display_barrier(bool asleep, uint32_t changed_ms);
esp_err_t slashvibe_action_input_port_submit(slashvibe_action_input_t input);
esp_err_t slashvibe_action_input_port_submit_at(slashvibe_action_input_t input, uint32_t sample_ms);
bool slashvibe_action_input_port_take_sample(slashvibe_action_input_t *input, uint32_t *sample_ms);
bool slashvibe_action_input_port_take(slashvibe_action_input_t *input);
void slashvibe_action_input_port_acknowledge_processed(void);
uint32_t slashvibe_action_input_port_processed_count(void);
void slashvibe_action_input_port_snapshot(
    slashvibe_action_input_port_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif
