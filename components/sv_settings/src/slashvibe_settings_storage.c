#include "storage.h"
#include "slashvibe_settings_sync.h"
#include "slashvibe_settings_brightness.h"
#include "slashvibe_joystick_mapping.h"
#include "nvs.h"

enum {
    CONFIG_SCHEMA = 1,
    CONFIG_BYTES = 10,
    VOLUME_SCHEMA = 1,
    VOLUME_BYTES = 7,
};
static const char ns[] = "sv_settings";
static const char key[] = "config";
static const char s_volume_key[] = "volume_v1";

sv_settings_t sv_settings_defaults(void)
{
    return (sv_settings_t){
        .revision = 1,
        .joystick_transform = SV_JOYSTICK_TRANSFORM_NORMAL,
        .brightness_percent = SV_SETTINGS_BRIGHTNESS_DEFAULT_PERCENT,
        .sound_effects = true,
        .startup_sound_enabled = true,
        .startup_preset = 0, /* RISE */
        .speaker_volume_bps = SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS,
        .speaker_volume_state = SV_SETTINGS_SPEAKER_VOLUME_UNSET,
    };
}

static bool valid(const sv_settings_t *settings)
{
    return settings && settings->revision &&
           sv_settings_snapshot_validate(settings, SV_SETTINGS_FIELD_KNOWN_MASK) == SV_SETTINGS_SYNC_OK;
}

esp_err_t sv_settings_load(sv_settings_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle;
    esp_err_t result = nvs_open(ns, NVS_READONLY, &handle);
    if(result != ESP_OK) return result;
    uint8_t bytes[CONFIG_BYTES];
    size_t size = sizeof(bytes);
    result = nvs_get_blob(handle, key, bytes, &size);
    nvs_close(handle);
    if(result != ESP_OK) return result;
    if(size != sizeof(bytes)) return ESP_ERR_INVALID_SIZE;
    if(bytes[0] != CONFIG_SCHEMA) return ESP_ERR_INVALID_VERSION;
    if(bytes[7] > 1 || bytes[8] > 1) return ESP_ERR_INVALID_ARG;
    sv_settings_t value = {
        .revision = bytes[1] | ((uint32_t)bytes[2] << 8) |
                    ((uint32_t)bytes[3] << 16) | ((uint32_t)bytes[4] << 24),
        .joystick_transform = bytes[5], .brightness_percent = bytes[6],
        .sound_effects = bytes[7], .startup_sound_enabled = bytes[8], .startup_preset = bytes[9],
        .speaker_volume_bps = SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS,
        .speaker_volume_state = SV_SETTINGS_SPEAKER_VOLUME_UNSET,
    };
    if(!valid(&value)) return ESP_ERR_INVALID_ARG;
    *out = value;
    return ESP_OK;
}

esp_err_t sv_settings_save(const sv_settings_t *settings)
{
    if(!valid(settings)) return ESP_ERR_INVALID_ARG;
    const uint32_t rev = settings->revision;
    const uint8_t bytes[CONFIG_BYTES] = {
        CONFIG_SCHEMA, (uint8_t)rev, (uint8_t)(rev >> 8), (uint8_t)(rev >> 16), (uint8_t)(rev >> 24),
        settings->joystick_transform, settings->brightness_percent,
        settings->sound_effects, settings->startup_sound_enabled, settings->startup_preset,
    };
    nvs_handle_t handle;
    esp_err_t result = nvs_open(ns, NVS_READWRITE, &handle);
    if(result != ESP_OK) return result;
    result = nvs_set_blob(handle, key, bytes, sizeof(bytes));
    if(result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return result;
}

esp_err_t sv_settings_load_speaker_volume(uint16_t *bps, uint32_t *revision)
{
    if (bps == NULL || revision == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t handle;
    esp_err_t result = nvs_open(ns, NVS_READONLY, &handle);
    if (result != ESP_OK) {
        return result;
    }
    uint8_t bytes[VOLUME_BYTES];
    size_t size = sizeof(bytes);
    result = nvs_get_blob(handle, s_volume_key, bytes, &size);
    nvs_close(handle);
    if (result != ESP_OK) {
        return result;
    }
    if (size != sizeof(bytes)) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (bytes[0] != VOLUME_SCHEMA) {
        return ESP_ERR_INVALID_VERSION;
    }
    const uint32_t saved_revision = (uint32_t)bytes[1] | ((uint32_t)bytes[2] << 8U) |
        ((uint32_t)bytes[3] << 16U) | ((uint32_t)bytes[4] << 24U);
    const uint16_t saved_bps = (uint16_t)bytes[5] | ((uint16_t)bytes[6] << 8U);
    if (saved_revision == 0U || saved_bps > SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS) {
        return ESP_ERR_INVALID_ARG;
    }
    *revision = saved_revision;
    *bps = saved_bps;
    return ESP_OK;
}

esp_err_t sv_settings_save_speaker_volume(uint16_t bps, uint32_t revision)
{
    if (revision == 0U || bps > SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint8_t bytes[VOLUME_BYTES] = {
        VOLUME_SCHEMA, (uint8_t)revision, (uint8_t)(revision >> 8U),
        (uint8_t)(revision >> 16U), (uint8_t)(revision >> 24U),
        (uint8_t)bps, (uint8_t)(bps >> 8U),
    };
    nvs_handle_t handle;
    esp_err_t result = nvs_open(ns, NVS_READWRITE, &handle);
    if (result != ESP_OK) {
        return result;
    }
    result = nvs_set_blob(handle, s_volume_key, bytes, sizeof(bytes));
    if (result == ESP_OK) {
        result = nvs_commit(handle);
    }
    nvs_close(handle);
    return result;
}
