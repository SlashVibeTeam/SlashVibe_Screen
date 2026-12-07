#include "slashvibe_builtin_sounds.h"

static const int16_t s_zen_volume_change[] = {
#include "../assets/volume-change.inc"
};

static const int16_t s_zen_invalid_drop[] = {
#include "../assets/invalid-drop.inc"
};

const uint8_t *sv_builtin_sound_samples(sv_feedback_cue_t cue, size_t *sample_count)
{
    if(sample_count == NULL) return NULL;
    *sample_count = 0U;
    if(cue == SV_FEEDBACK_TASK_STATE_CHANGE) {
        *sample_count = sizeof(s_zen_volume_change) / sizeof(s_zen_volume_change[0]);
        return (const uint8_t *)s_zen_volume_change;
    }
    if(cue == SV_FEEDBACK_VOICE_START || cue == SV_FEEDBACK_VOICE_STOP) {
        *sample_count = sizeof(s_zen_invalid_drop) / sizeof(s_zen_invalid_drop[0]);
        return (const uint8_t *)s_zen_invalid_drop;
    }
    return NULL;
}

#define BUILTIN_PCM_SLOT(slot, name) \
    case slot: { \
        extern const uint8_t start_##name[] __asm__("_binary_slashvibe_feedback_" #name "_pcm_start"); \
        extern const uint8_t end_##name[] __asm__("_binary_slashvibe_feedback_" #name "_pcm_end"); \
        *sample_count = ((uintptr_t)end_##name - (uintptr_t)start_##name) / sizeof(int16_t); \
        return start_##name; \
    }

const uint8_t *sv_builtin_sound_slot_samples(sv_builtin_sound_slot_t slot, size_t *sample_count)
{
    if(sample_count == NULL) return NULL;
    *sample_count = 0U;
    switch(slot) {
#ifdef SV_BUILTIN_PCM_STARTUP
        BUILTIN_PCM_SLOT(SV_BUILTIN_SOUND_STARTUP, startup)
#endif
#ifdef SV_BUILTIN_PCM_ATTENTION
        BUILTIN_PCM_SLOT(SV_BUILTIN_SOUND_ATTENTION, attention)
#endif
#ifdef SV_BUILTIN_PCM_READY
        BUILTIN_PCM_SLOT(SV_BUILTIN_SOUND_READY, ready)
#endif
#ifdef SV_BUILTIN_PCM_ERROR
        BUILTIN_PCM_SLOT(SV_BUILTIN_SOUND_ERROR, error)
#endif
        default: return NULL;
    }
}
