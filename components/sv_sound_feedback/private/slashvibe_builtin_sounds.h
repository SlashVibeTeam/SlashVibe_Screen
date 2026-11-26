#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sv_sound_feedback_types.h"

/* Firmware built-in sound effects: 32 kHz, mono, signed PCM16; does not occupy the upload sound effect partition. */
const int16_t *sv_builtin_sound_samples(sv_feedback_cue_t cue, size_t *sample_count);
