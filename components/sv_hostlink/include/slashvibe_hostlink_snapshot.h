#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "slashvibe_hostlink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_OK = 0,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_ARGUMENT,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_LENGTH,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_CRC_MISMATCH,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_UNSUPPORTED_VERSION,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_UNSUPPORTED_MODE,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_SEQUENCE_MISMATCH,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_BODY,
    SLASHVIBE_HOSTLINK_SNAPSHOT_PARSE_INVALID_UTF8,
} slashvibe_hostlink_snapshot_parse_result_t;

bool slashvibe_hostlink_snapshot_parse_payload(const uint8_t *payload,
                                               uint32_t len,
                                               uint64_t frame_sequence,
                                               uint32_t now_ms,
                                               slashvibe_card_state_t *selected_card,
                                               slashvibe_cards_state_t *cards);
/* Caller verified the complete message envelope before delivery. */
bool slashvibe_hostlink_snapshot_decode_body(const uint8_t *payload,
                                               uint32_t len,
                                               uint64_t frame_sequence,
                                               uint32_t now_ms,
                                               slashvibe_card_state_t *selected_card,
                                               slashvibe_cards_state_t *cards);

#ifdef __cplusplus
}
#endif
