#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sv_sound_feedback_types.h"

enum { SV_BUILTIN_SOUND_SAMPLE_RATE_HZ = 32000U };

typedef enum {
    SV_BUILTIN_SOUND_STARTUP,
    SV_BUILTIN_SOUND_ATTENTION,
    SV_BUILTIN_SOUND_READY,
    SV_BUILTIN_SOUND_ERROR,
} sv_builtin_sound_slot_t;

/* The firmware embeds 32 kHz mono PCM16 cues. */
const uint8_t *sv_builtin_sound_samples(sv_feedback_cue_t cue, size_t *sample_count);
const uint8_t *sv_builtin_sound_slot_samples(sv_builtin_sound_slot_t slot, size_t *sample_count);
