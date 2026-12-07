#include "platform.h"
#include "bsp/speaker_playback.h"
#include "sv_sound_feedback.h"
#include "slashvibe_brightness_runtime.h"

_Static_assert((int)SV_SPEAKER_VOLUME_MAX_BPS == (int)SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS,
               "Device settings and BSP use the same volume scale");

static esp_err_t apply(const sv_settings_t *snapshot,
                       uint32_t field_mask)
{
    if(snapshot == NULL) return ESP_ERR_INVALID_ARG;
    if((field_mask & SV_SETTINGS_FIELD_BRIGHTNESS) != 0U &&
       sv_brightness_runtime_current() != snapshot->brightness_percent) {
        esp_err_t result = sv_brightness_runtime_apply(snapshot->brightness_percent);
        if(result != ESP_OK) return result;
    }
    if((field_mask & (SV_SETTINGS_FIELD_SOUND_EFFECTS |
                      SV_SETTINGS_FIELD_STARTUP_SOUND |
                      SV_SETTINGS_FIELD_STARTUP_PRESET)) != 0U &&
       (board_audio_diag_enabled() != snapshot->sound_effects ||
        board_audio_diag_startup_enabled() != snapshot->startup_sound_enabled ||
        board_audio_diag_startup_preset_get() != snapshot->startup_preset)) {
        esp_err_t result = board_audio_diag_apply_preferences_runtime(
            snapshot->sound_effects,
            snapshot->startup_sound_enabled,
            snapshot->startup_preset);
        if (result != ESP_OK) {
            return result;
        }
    }
    if ((field_mask & SV_SETTINGS_FIELD_SPEAKER_VOLUME) != 0U) {
        return sv_speaker_set_volume_bps(snapshot->speaker_volume_bps);
    }
    return ESP_OK;
}

static void readback(sv_settings_t *snapshot)
{
    if(snapshot == NULL) return;
    snapshot->brightness_percent = sv_brightness_runtime_current();
    snapshot->sound_effects = board_audio_diag_enabled();
    snapshot->startup_sound_enabled = board_audio_diag_startup_enabled();
    snapshot->startup_preset = (uint8_t)board_audio_diag_startup_preset_get();
    snapshot->speaker_volume_bps = sv_speaker_get_volume_bps();
}

esp_err_t sv_settings_service_init(void)
{
    const sv_settings_platform_t port = {
        .apply = apply,
        .readback = readback,
        .supports_speaker_volume = true,
    };
    return sv_settings_init(&port);
}
