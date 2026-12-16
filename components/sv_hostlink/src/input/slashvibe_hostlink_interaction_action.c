#include "slashvibe_hostlink_interaction_action.h"
#include "slashvibe_hostlink_protocol.h"

size_t slashvibe_hostlink_interaction_action_encode_payload(
    const slashvibe_hostlink_interaction_action_t *action, uint8_t *out, size_t capacity)
{
    if(!action || !out || !action->sequence || !action->task_id || !action->snapshot_sequence)
        return 0;
    size_t length = 22;
    switch(action->action) {
    case SLASHVIBE_INTERACTION_ACTION_SUBMIT_WAITING_OPTION:
        if(!action->waiting_id || !action->choices || action->choices > 0x3f) return 0;
        length += action->dictation_round ? 13 : 9;
        break;
    case SLASHVIBE_INTERACTION_ACTION_PREVIOUS_QUESTION:
    case SLASHVIBE_INTERACTION_ACTION_SKIP_QUESTION:
        if(!action->waiting_id || action->choices || action->dictation_round) return 0;
        length += 8;
        break;
    case SLASHVIBE_INTERACTION_ACTION_OPEN_HOST_SESSION:
        if(action->choices || action->dictation_round) return 0;
        if(action->waiting_id) length += 8;
        break;
    case SLASHVIBE_INTERACTION_ACTION_RETURN_HOST_SESSION:
        if(action->waiting_id || action->choices || action->dictation_round) return 0;
        break;
    default: return 0;
    }
    if(capacity < length) return 0;
    out[0] = SLASHVIBE_HOSTLINK_OPCODE_INTERACTION_ACTION;
    out[1] = (uint8_t)action->action;
    slashvibe_hostlink_write_le32(out + 2, action->sequence);
    slashvibe_hostlink_write_le64(out + 6, action->task_id);
    slashvibe_hostlink_write_le64(out + 14, action->snapshot_sequence);
    if(action->waiting_id) slashvibe_hostlink_write_le64(out + 22, action->waiting_id);
    if(action->choices) out[30] = action->choices;
    if(action->dictation_round) slashvibe_hostlink_write_le32(out + 31, action->dictation_round);
    return length;
}
