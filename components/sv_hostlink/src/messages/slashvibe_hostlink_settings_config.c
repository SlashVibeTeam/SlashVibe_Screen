#include "slashvibe_hostlink_settings_config.h"

#include "slashvibe_settings_service.h"

bool slashvibe_hostlink_settings_config_handle(
    const uint8_t *payload,
    size_t payload_len,
    uint8_t response[SV_SETTINGS_SYNC_PAYLOAD_SIZE])
{
    if(response == NULL) return false;
    sv_settings_sync_message_t command = {0};
    const sv_settings_sync_status_t decode_status =
        sv_settings_sync_decode(payload, payload_len, &command);
    sv_settings_sync_message_t result = {
        .kind = payload_len >= 2U && payload != NULL &&
                        payload[1] == SV_SETTINGS_SYNC_COMMAND_GET_SNAPSHOT ?
                    SV_SETTINGS_SYNC_RESPONSE_SNAPSHOT :
                    SV_SETTINGS_SYNC_RESPONSE_PATCH_RESULT,
        .status = decode_status,
        .request_id = payload_len >= 8U && payload != NULL ?
            (uint32_t)payload[4] | ((uint32_t)payload[5] << 8U) |
                ((uint32_t)payload[6] << 16U) | ((uint32_t)payload[7] << 24U) : 0U,
    };
    sv_settings_t authoritative;
    if(sv_settings_service_get_with_timeout(&authoritative, 0U)) {
        result.authoritative_revision = authoritative.revision;
        result.field_mask = SV_SETTINGS_FIELD_KNOWN_MASK;
        result.snapshot = authoritative;
    }
    if(decode_status == SV_SETTINGS_SYNC_OK &&
       !sv_settings_service_handle_deferred(&command, &result, 0U)) {
        return false;
    }
    return sv_settings_sync_encode(&result, response,
                                   SV_SETTINGS_SYNC_PAYLOAD_SIZE);
}

bool slashvibe_hostlink_settings_config_reset_session(uint32_t timeout_ms)
{
    return sv_settings_service_reset_session_with_timeout(timeout_ms);
}
