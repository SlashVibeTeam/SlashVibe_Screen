#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SV_FEEDBACK_NAVIGATE,
    SV_FEEDBACK_ENTER,
    SV_FEEDBACK_BACK,
    SV_FEEDBACK_CONFIRM,
    SV_FEEDBACK_CANCEL,
    SV_FEEDBACK_BOUNDARY,
    SV_FEEDBACK_ATTENTION,
    SV_FEEDBACK_READY,
    SV_FEEDBACK_ERROR,
    SV_FEEDBACK_TASK_STATE_CHANGE,
    SV_FEEDBACK_VOICE_START,
    SV_FEEDBACK_VOICE_STOP,
} sv_feedback_cue_t;

typedef struct {
    bool ptt_active;
    bool usb_audio_streaming;
    bool ota_active;
} sv_feedback_suppression_t;

#ifdef __cplusplus
extern "C" {
#endif

uint8_t sv_feedback_cue_priority(sv_feedback_cue_t cue);
bool sv_feedback_suppression_is_active(const sv_feedback_suppression_t *suppression);

#ifdef __cplusplus
}
#endif
