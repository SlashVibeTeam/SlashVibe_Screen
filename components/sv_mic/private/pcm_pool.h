#pragma once

#include <stdbool.h>
#include "sv_mic/sv_mic_audio.h"

void sv_mic_pcm_prepare_idle_capture(void);
void sv_mic_pcm_pool_limit_preroll(bool incoming);
/* Only the current PCM consumer, before taking its first frame. Never waits. */
void sv_mic_pcm_pool_discard_preroll(void);
bool sv_mic_pcm_pool_ready(void);
sv_mic_pcm_frame_t *sv_mic_pcm_pool_take(uint32_t timeout_ms);
bool sv_mic_pcm_pool_return(sv_mic_pcm_frame_t *frame);
sv_mic_pcm_owner_t sv_mic_pcm_owner(void);
uint32_t sv_mic_pcm_conflicts(void);
