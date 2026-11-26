#include "sv_hostlink_receiver.h"

static sv_hostlink_task_ack_t s_completed_ack;

static void reset(void)
{
    sv_hostlink_fragments_reset();
    s_completed_ack = (sv_hostlink_task_ack_t){0};
}

static slashvibe_hostlink_snapshot_result_t feed_hdlc(
    const uint8_t *frame, uint16_t length, uint32_t now_ms, uint32_t timeout_ms,
    sv_hostlink_publish_fn publish, sv_hostlink_receive_result_t *out)
{
    sv_hostlink_message_t message = {0};
    slashvibe_hostlink_snapshot_result_t result =
        sv_hostlink_fragments_feed_hdlc(frame, length, now_ms, &message);
    *out = (sv_hostlink_receive_result_t){.sequence = message.sequence};
    if(result == SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE) {
        out->ack = s_completed_ack;
        out->ack.duplicate = true;
        return result;
    }
    if(result != SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE) return result;

    out->parse = sv_hostlink_verify_snapshot(&message);
    if(message.data[0] != 6) out->parse = SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_UNSUPPORTED_VERSION;
    if(out->parse != SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK) {
        sv_hostlink_fragments_abort(message.sequence);
        return SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_ERROR;
    }
    result = publish(&message, now_ms, timeout_ms, out);
    out->sequence = message.sequence;
    if((result == SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE && out->committed) ||
       result == SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE) {
        s_completed_ack = out->ack;
        sv_hostlink_fragments_confirm(message.sequence, now_ms);
    } else {
        out->committed = false;
        sv_hostlink_fragments_abort(message.sequence);
    }
    return result;
}

const sv_hostlink_snapshot_channel_t sv_hostlink_snapshot_channel = {
    .reset = reset,
    .feed_hdlc = feed_hdlc,
};
