#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sv_settings.h"
#include "slashvibe_settings_sync.h"
#include "slashvibe_joystick_mapping.h"

typedef struct {
    esp_err_t (*apply)(const sv_settings_t *snapshot, uint32_t field_mask);
    void (*readback)(sv_settings_t *snapshot);
    bool supports_speaker_volume;
} sv_settings_platform_t;

esp_err_t sv_settings_init(const sv_settings_platform_t *platform);
bool sv_settings_service_get(sv_settings_t *snapshot);
bool sv_settings_service_get_with_timeout(sv_settings_t *snapshot,
                                          uint32_t timeout_ms);
bool sv_settings_service_is_ready(void);
bool sv_settings_service_is_ready_with_timeout(uint32_t timeout_ms,
                                               bool *out_ready);
sv_settings_sync_status_t sv_settings_service_apply(
    uint32_t field_mask,
    const sv_settings_t *values,
    sv_settings_t *authoritative);
bool sv_settings_service_reset_session_with_timeout(uint32_t timeout_ms);
bool sv_settings_service_handle_deferred(
    const sv_settings_sync_message_t *command,
    sv_settings_sync_message_t *response,
    uint32_t timeout_ms);
esp_err_t sv_settings_service_retry_persistence(void);
#ifdef SLASHVIBE_HOST_TEST
void sv_settings_service_test_fail_try_lock(bool fail);
#endif
