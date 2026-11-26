#include "slashvibe_builtin_sounds.h"

static const int16_t s_zen_volume_change[] = {
#include "../assets/volume-change.inc"
};

static const int16_t s_zen_invalid_drop[] = {
#include "../assets/invalid-drop.inc"
};

const int16_t *sv_builtin_sound_samples(sv_feedback_cue_t cue, size_t *sample_count)
{
    if(sample_count == NULL) return NULL;
    *sample_count = 0U;
    if(cue == SV_FEEDBACK_TASK_STATE_CHANGE) {
        *sample_count = sizeof(s_zen_volume_change) / sizeof(s_zen_volume_change[0]);
        return s_zen_volume_change;
    }
    if(cue == SV_FEEDBACK_VOICE_START || cue == SV_FEEDBACK_VOICE_STOP) {
        *sample_count = sizeof(s_zen_invalid_drop) / sizeof(s_zen_invalid_drop[0]);
        return s_zen_invalid_drop;
    }
    return NULL;
}
