#pragma once

#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool available;
    bool has_card;
    uint8_t count;
    uint8_t selected_index;
    uint64_t snapshot_sequence;
    slashvibe_provider_t provider;
    slashvibe_board_state_t board_state;
    char title[65];
} slashvibe_hostlink_snapshot_log_t;

void slashvibe_hostlink_snapshot_log(const slashvibe_hostlink_snapshot_log_t *summary);

#ifdef __cplusplus
}
#endif
