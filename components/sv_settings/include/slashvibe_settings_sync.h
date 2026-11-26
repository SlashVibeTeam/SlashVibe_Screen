#pragma once

#include "sv_settings_values.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    SV_SETTINGS_SYNC_WIRE_VERSION = 1U,
    SV_SETTINGS_SYNC_SCHEMA = 2U,
    SV_SETTINGS_SYNC_LEGACY_SCHEMA = 1U,
    SV_SETTINGS_SYNC_PAYLOAD_SIZE = 36U,
    SV_SETTINGS_SYNC_COMMAND_GET_SNAPSHOT = 1U,
    SV_SETTINGS_SYNC_COMMAND_APPLY_PATCH = 2U,
    SV_SETTINGS_SYNC_RESPONSE_SNAPSHOT = 1U,
    SV_SETTINGS_SYNC_RESPONSE_PATCH_RESULT = 2U,
};

typedef struct {
    uint8_t kind;
    sv_settings_sync_status_t status;
    uint8_t flags;
    uint32_t request_id;
    uint32_t expected_revision;
    uint32_t authoritative_revision;
    uint32_t field_mask;
    sv_settings_t snapshot;
    uint32_t detail;
} sv_settings_sync_message_t;

sv_settings_sync_status_t sv_settings_snapshot_validate(
    const sv_settings_t *snapshot,
    uint32_t field_mask);
bool sv_settings_sync_encode(const sv_settings_sync_message_t *message,
                             uint8_t *payload,
                             size_t capacity);
sv_settings_sync_status_t sv_settings_sync_decode(
    const uint8_t *payload,
    size_t payload_len,
    sv_settings_sync_message_t *message);
bool sv_settings_sync_request_equal(const sv_settings_sync_message_t *lhs,
                                    const sv_settings_sync_message_t *rhs);
