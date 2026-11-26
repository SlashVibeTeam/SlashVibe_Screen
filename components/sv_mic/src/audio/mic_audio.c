#include "sv_mic/sv_mic_audio.h"
#include "slashvibe_mic_control_runtime.h"

float sv_mic_audio_level(void)
{
    return slashvibe_mic_control_audio_level();
}
