#include "audio/feedback_bindings.h"
#include "sv_sound_feedback.h"
#include "sv_hostlink_platform.h"
#include "esp_log.h"
#include "bsp/usb_audio.h"
#include "usb_ota_session_runtime.h"

static sv_feedback_suppression_t suppression(void)
{
    return (sv_feedback_suppression_t){
        .usb_audio_streaming = usb_audio_runtime_is_streaming(),
        .ota_active = usb_ota_session_runtime_is_active(),
    };
}

static bool recording_allowed(uint32_t session, uint32_t binding)
{
    return sv_hostlink_recording_binding_current(session, binding) &&
           !usb_audio_runtime_speaker_active() && !usb_ota_session_runtime_is_active();
}

static void recording_transition(uint32_t session, uint32_t binding, uint32_t round, bool started)
{
    sv_sound_feedback_result_t result = sv_sound_feedback_recording_transition(session, binding, round, started);
    if(result == SV_SOUND_FEEDBACK_BUSY || result == SV_SOUND_FEEDBACK_UNAVAILABLE)
        ESP_LOGW("feedback", "recording cue unavailable: %u", (unsigned)result);
}

esp_err_t sv_sound_feedback_platform_start(void)
{
    const sv_sound_feedback_platform_t platform = {
        .suppression = suppression,
        .recording_allowed = recording_allowed,
    };
    esp_err_t result = sv_sound_feedback_set_platform(&platform);
    if(result != ESP_OK) return result;
    result = sv_hostlink_set_recording_listener(recording_transition);
    return result == ESP_OK ? board_audio_diag_init_async() : result;
}
