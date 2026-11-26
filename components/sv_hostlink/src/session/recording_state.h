#pragma once
#include "slashvibe_hostlink_protocol.h"

typedef struct {
    uint32_t round;
    bool active;
} sv_recording_state_t;

/* Admit and collect edge data in rounds within the current business session. The data is cleared by the session owner during the transition. */
static inline bool sv_recording_accept(sv_recording_state_t *state, const uint8_t *body,
                                       size_t size, uint32_t *round, bool *started)
{
    if(size != 7 || body[0] != SLASHVIBE_HOSTLINK_OPCODE_RECORDING_STATE ||
       body[1] != 1 || (body[2] != 1 && body[2] != 2)) return false;
    uint32_t id = (uint32_t)body[3] | ((uint32_t)body[4] << 8) |
                  ((uint32_t)body[5] << 16) | ((uint32_t)body[6] << 24);
    bool start = body[2] == 1;
    if(id == 0 || (start ? id <= state->round : (!state->active || id != state->round))) return false;
    state->round = id;
    state->active = start;
    *round = id;
    *started = start;
    return true;
}
