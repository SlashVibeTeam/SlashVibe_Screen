#include "slashvibe_settings_sync.h"

#include <string.h>

#include "slashvibe_settings_brightness.h"
#include "slashvibe_joystick_mapping.h"

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8U);
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) |
           ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U);
}

static void write_le16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8U);
}

static void write_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8U);
    p[2] = (uint8_t)(value >> 16U);
    p[3] = (uint8_t)(value >> 24U);
}

sv_settings_sync_status_t sv_settings_snapshot_validate(
    const sv_settings_t *snapshot,
    uint32_t field_mask)
{
    if(snapshot == NULL) return SV_SETTINGS_SYNC_INVALID_REQUEST;
    if((field_mask & ~SV_SETTINGS_FIELD_KNOWN_MASK) != 0U) {
        return SV_SETTINGS_SYNC_UNKNOWN_FIELD;
    }
    const uint32_t joystick_mask = field_mask & SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM;
    if(joystick_mask != 0U && joystick_mask != SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM) {
        return SV_SETTINGS_SYNC_INVALID_REQUEST;
    }
    if(((field_mask & SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM) != 0U &&
        snapshot->joystick_transform > SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL_ROTATE_LEFT_90) ||
       ((field_mask & SV_SETTINGS_FIELD_BRIGHTNESS) != 0U &&
        (snapshot->brightness_percent < SV_SETTINGS_BRIGHTNESS_MIN_PERCENT ||
         snapshot->brightness_percent > SV_SETTINGS_BRIGHTNESS_MAX_PERCENT)) ||
       ((field_mask & SV_SETTINGS_FIELD_STARTUP_PRESET) != 0U &&
        snapshot->startup_preset >= SV_SETTINGS_STARTUP_PRESET_COUNT)) {
        return SV_SETTINGS_SYNC_INVALID_VALUE;
    }
    return SV_SETTINGS_SYNC_OK;
}

bool sv_settings_sync_encode(const sv_settings_sync_message_t *message,
                             uint8_t *payload,
                             size_t capacity)
{
    if(message == NULL || payload == NULL || capacity < SV_SETTINGS_SYNC_PAYLOAD_SIZE) {
        return false;
    }
    memset(payload, 0, SV_SETTINGS_SYNC_PAYLOAD_SIZE);
    payload[0] = SV_SETTINGS_SYNC_WIRE_VERSION;
    payload[1] = message->kind;
    payload[2] = (uint8_t)message->status;
    payload[3] = message->flags;
    write_le32(payload + 4, message->request_id);
    write_le32(payload + 8, message->expected_revision);
    write_le32(payload + 12, message->authoritative_revision);
    write_le32(payload + 16, message->field_mask);
    write_le16(payload + 20, SV_SETTINGS_SYNC_SCHEMA);
    payload[22] = message->snapshot.joystick_transform;
    payload[23] = 0U;
    payload[24] = message->snapshot.brightness_percent;
    payload[25] = message->snapshot.sound_effects ? 1U : 0U;
    payload[26] = message->snapshot.startup_sound_enabled ? 1U : 0U;
    payload[27] = message->snapshot.startup_preset;
    write_le32(payload + 28, message->detail);
    return true;
}

sv_settings_sync_status_t sv_settings_sync_decode(
    const uint8_t *payload,
    size_t payload_len,
    sv_settings_sync_message_t *message)
{
    if(payload == NULL || message == NULL || payload_len != SV_SETTINGS_SYNC_PAYLOAD_SIZE) {
        return SV_SETTINGS_SYNC_INVALID_REQUEST;
    }
    const uint16_t schema = read_le16(payload + 20);
    if(payload[0] != SV_SETTINGS_SYNC_WIRE_VERSION ||
       (schema != SV_SETTINGS_SYNC_SCHEMA && schema != SV_SETTINGS_SYNC_LEGACY_SCHEMA)) {
        return SV_SETTINGS_SYNC_UNSUPPORTED_SCHEMA;
    }
    if(read_le32(payload + 32) != 0U || payload[25] > 1U || payload[26] > 1U ||
       (schema == SV_SETTINGS_SYNC_SCHEMA &&
        (payload[23] != 0U ||
         payload[22] > SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL_ROTATE_LEFT_90)) ||
       (schema == SV_SETTINGS_SYNC_LEGACY_SCHEMA &&
        (payload[22] > SV_JOYSTICK_ROTATION_COUNTERCLOCKWISE || payload[23] > 3U))) {
        return SV_SETTINGS_SYNC_INVALID_REQUEST;
    }
    const uint8_t joystick_transform = schema == SV_SETTINGS_SYNC_LEGACY_SCHEMA
        ? (payload[22] == SV_JOYSTICK_ROTATION_COUNTERCLOCKWISE
            ? (uint8_t)((4U - payload[23]) % 4U) : payload[23])
        : payload[22];
    *message = (sv_settings_sync_message_t) {
        .kind = payload[1],
        .status = (sv_settings_sync_status_t)payload[2],
        .flags = payload[3],
        .request_id = read_le32(payload + 4),
        .expected_revision = read_le32(payload + 8),
        .authoritative_revision = read_le32(payload + 12),
        .field_mask = read_le32(payload + 16),
        .snapshot = {
            .revision = read_le32(payload + 12),
            .joystick_transform = joystick_transform,
            .brightness_percent = payload[24],
            .sound_effects = payload[25] != 0U,
            .startup_sound_enabled = payload[26] != 0U,
            .startup_preset = payload[27],
        },
        .detail = read_le32(payload + 28),
    };
    return SV_SETTINGS_SYNC_OK;
}

bool sv_settings_sync_request_equal(const sv_settings_sync_message_t *lhs,
                                    const sv_settings_sync_message_t *rhs)
{
    return lhs != NULL && rhs != NULL && lhs->kind == rhs->kind &&
           lhs->status == rhs->status && lhs->flags == rhs->flags &&
           lhs->request_id == rhs->request_id &&
           lhs->expected_revision == rhs->expected_revision &&
           lhs->authoritative_revision == rhs->authoritative_revision &&
           lhs->field_mask == rhs->field_mask &&
           lhs->snapshot.joystick_transform == rhs->snapshot.joystick_transform &&
           lhs->snapshot.brightness_percent == rhs->snapshot.brightness_percent &&
           lhs->snapshot.sound_effects == rhs->snapshot.sound_effects &&
           lhs->snapshot.startup_sound_enabled == rhs->snapshot.startup_sound_enabled &&
           lhs->snapshot.startup_preset == rhs->snapshot.startup_preset &&
           lhs->detail == rhs->detail;
}
