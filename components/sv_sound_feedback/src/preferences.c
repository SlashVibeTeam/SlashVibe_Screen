#include "feedback_internal.h"

size_t board_audio_diag_startup_preset_get(void)
{
    return (size_t)sv_sound_startup_preset;
}

bool board_audio_diag_enabled(void) { return sv_sound_effects_enabled; }
bool board_audio_diag_startup_enabled(void) { return sv_sound_startup_enabled; }

atomic_bool sv_sound_effects_enabled = true;
atomic_bool sv_sound_startup_enabled = true;
_Atomic(board_audio_diag_startup_preset_t) sv_sound_startup_preset = BOARD_AUDIO_DIAG_STARTUP_PRESET_RISE;
