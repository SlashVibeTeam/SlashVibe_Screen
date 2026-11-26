#pragma once
#include "slashvibe_sound_assets.h"
/* One owner serializes asset commands, cancellation, expiry and binding reset. */
enum { SV_SOUND_RESULT_SIZE = 10, SV_SOUND_UPLOAD_IDLE_MS = 15000 };
typedef struct {
    uint32_t highest_id;
    uint32_t active_id;
    uint32_t progress_ms;
    uint8_t active_slot;
} sv_sound_upload_t;

size_t sv_sound_upload_receive(sv_sound_upload_t *state, const uint8_t *body, size_t size,
                               bool busy, uint32_t now_ms, uint8_t result[SV_SOUND_RESULT_SIZE]);
size_t sv_sound_upload_cancel(sv_sound_upload_t *state, esp_err_t error,
                              uint8_t result[SV_SOUND_RESULT_SIZE]);
size_t sv_sound_upload_expire(sv_sound_upload_t *state, uint32_t now_ms,
                              uint8_t result[SV_SOUND_RESULT_SIZE]);
void sv_sound_upload_reset(sv_sound_upload_t *state);
