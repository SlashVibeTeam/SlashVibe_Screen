#include "hostlink/sound_assets.h"
#include "slashvibe_hostlink_protocol.h"
#include "sv_sound_feedback.h"

static size_t terminal(uint8_t *out, uint8_t slot, uint32_t id, esp_err_t error)
{
    out[0] = 0x38;
    out[1] = slot;
    slashvibe_hostlink_write_le32(out + 2, id);
    slashvibe_hostlink_write_le32(out + 6, (uint32_t)error);
    return SV_SOUND_RESULT_SIZE;
}

size_t sv_sound_upload_cancel(sv_sound_upload_t *s, esp_err_t error, uint8_t out[SV_SOUND_RESULT_SIZE])
{
    if(!s->active_id) return 0;
    sv_sound_asset_abort();
    size_t size = terminal(out, s->active_slot, s->active_id, error);
    s->active_id = 0;
    return size;
}

size_t sv_sound_upload_expire(sv_sound_upload_t *s, uint32_t now, uint8_t out[SV_SOUND_RESULT_SIZE])
{
    if(!s->active_id || now - s->progress_ms < SV_SOUND_UPLOAD_IDLE_MS) return 0;
    return sv_sound_upload_cancel(s, ESP_ERR_TIMEOUT, out);
}

void sv_sound_upload_reset(sv_sound_upload_t *s)
{
    if(s->active_id) sv_sound_asset_abort();
    *s = (sv_sound_upload_t){0};
}

size_t sv_sound_upload_receive(sv_sound_upload_t *s, const uint8_t *body, size_t size,
                               bool busy, uint32_t now, uint8_t out[SV_SOUND_RESULT_SIZE])
{
    if(!body || size < 6) return 0;
    uint8_t type = body[0], slot = body[1];
    uint32_t id = slashvibe_hostlink_read_le32(body + 2);
    if(!id || type < 0x34 || type > 0x37) return 0;
    if(id != s->active_id) {
        if(id <= s->highest_id) return 0;
        s->highest_id = id;
        if(slot >= SV_SOUND_ASSET_SLOT_COUNT) return terminal(out, slot, id, ESP_ERR_INVALID_ARG);
        if(s->active_id || busy) return terminal(out, slot, id, ESP_ERR_INVALID_STATE);
        if(type == SLASHVIBE_HOSTLINK_OPCODE_SOUND_ASSET_CLEAR && size == 6)
            return terminal(out, slot, id, sv_sound_asset_clear_slot((sv_sound_asset_slot_t)slot));
        if(type != SLASHVIBE_HOSTLINK_OPCODE_SOUND_ASSET_BEGIN || size != 42)
            return terminal(out, slot, id, ESP_ERR_INVALID_ARG);
        board_audio_diag_force_off();
        esp_err_t error = sv_sound_asset_upload_begin((sv_sound_asset_slot_t)slot, id,
            slashvibe_hostlink_read_le32(body + 6), body + 10);
        if(error != ESP_OK) return terminal(out, slot, id, error);
        s->active_id = id;
        s->active_slot = slot;
        s->progress_ms = now;
        return 0;
    }
    if(busy || slot != s->active_slot) return sv_sound_upload_cancel(s, ESP_ERR_INVALID_STATE, out);
    if(type == SLASHVIBE_HOSTLINK_OPCODE_SOUND_ASSET_BEGIN) return 0;
    if(type == SLASHVIBE_HOSTLINK_OPCODE_SOUND_ASSET_DATA && size > 10 && size <= 522) {
        esp_err_t error = sv_sound_asset_upload_write((sv_sound_asset_slot_t)slot, id,
            slashvibe_hostlink_read_le32(body + 6), body + 10, size - 10);
        if(error != ESP_OK) return sv_sound_upload_cancel(s, error, out);
        s->progress_ms = now;
        return 0;
    }
    if(type == SLASHVIBE_HOSTLINK_OPCODE_SOUND_ASSET_END && size == 6) {
        esp_err_t error = sv_sound_asset_upload_end((sv_sound_asset_slot_t)slot, id);
        s->active_id = 0;
        return terminal(out, slot, id, error);
    }
    return sv_sound_upload_cancel(s, ESP_ERR_INVALID_SIZE, out);
}
