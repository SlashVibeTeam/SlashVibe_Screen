#pragma once

#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_hostlink_snapshot.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MIN 22U
#define SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MAX (256U * 1024U)
#define SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_HEADER_SIZE 16U
#define SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_DATA_MAX 256U
#define SLASHVIBE_HOSTLINK_SNAPSHOT_CHUNK_COUNT_MAX \
    ((SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MAX + \
      SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_DATA_MAX - 1U) / \
     SLASHVIBE_HOSTLINK_SNAPSHOT_FRAGMENT_DATA_MAX)

typedef enum {
    SLASHVIBE_HOSTLINK_SNAPSHOT_INCOMPLETE = 0,
    SLASHVIBE_HOSTLINK_SNAPSHOT_COMPLETE,
    SLASHVIBE_HOSTLINK_SNAPSHOT_DUPLICATE_COMPLETE,
    SLASHVIBE_HOSTLINK_SNAPSHOT_OLD_FRAME,
    SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_HEADER,
    SLASHVIBE_HOSTLINK_SNAPSHOT_INVALID_RANGE,
    SLASHVIBE_HOSTLINK_SNAPSHOT_TOO_LARGE,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_ERROR,
} slashvibe_hostlink_snapshot_result_t;

/* Serialized by the HostLink session owner. data is valid until the next feed.
 * COMPLETE means all chunks arrived. Confirm only after the consumer commits. */
typedef struct {
    const uint8_t *data;
    uint32_t size;
    uint64_t sequence;
} sv_hostlink_message_t;

/* Transaction envelope: sequence at offset 2 and trailing CRC32. */
static inline slashvibe_hostlink_snapshot_parse_result_t
sv_hostlink_verify_snapshot(const sv_hostlink_message_t *message)
{
    if(message == NULL || message->data == NULL ||
       message->size < SLASHVIBE_HOSTLINK_SNAPSHOT_PAYLOAD_MIN) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_LENGTH;
    }
    const uint32_t size = message->size - 4U;
    if(slashvibe_hostlink_crc32_reflected(message->data, size) !=
       slashvibe_hostlink_read_le32(message->data + size)) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_CRC_MISMATCH;
    }
    if(message->sequence == 0 || slashvibe_hostlink_read_le64(message->data + 2) != message->sequence) {
        return SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_SEQUENCE_MISMATCH;
    }
    return SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK;
}

void sv_hostlink_fragments_reset(void);
slashvibe_hostlink_snapshot_result_t sv_hostlink_fragments_feed_hdlc(
    const uint8_t *frame, uint16_t size, uint32_t now_ms, sv_hostlink_message_t *out);
bool sv_hostlink_fragments_abort(uint64_t sequence);
void sv_hostlink_fragments_confirm(uint64_t sequence, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
