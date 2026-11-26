#include "uac_pcm_reader.h"

#include <string.h>
#include "slashvibe_mic_control_runtime.h"

static esp_err_t release_frame(sv_uac_pcm_reader_t *reader)
{
    if (!reader->borrow.frame) return ESP_OK;
    esp_err_t result = sv_mic_pcm_return(reader->session, reader->borrow);
    if (result == ESP_OK) {
        reader->borrow = (sv_mic_pcm_borrow_t){0};
        reader->offset = 0;
    }
    return result;
}

esp_err_t sv_uac_pcm_close(sv_uac_pcm_reader_t *reader)
{
    if (!reader) return ESP_ERR_INVALID_ARG;
    esp_err_t result = release_frame(reader);
    if (result != ESP_OK || !reader->session) return result;
    result = sv_mic_pcm_close(reader->session);
    if (result == ESP_OK) reader->session = 0;
    return result;
}

esp_err_t sv_uac_pcm_read(sv_uac_pcm_reader_t *reader, uint8_t *buffer,
                          size_t length, size_t *bytes_read)
{
    if (!bytes_read) return ESP_ERR_INVALID_ARG;
    *bytes_read = 0;
    if (!reader || !buffer || length == 0 || length % sizeof(int16_t))
        return ESP_ERR_INVALID_ARG;
    memset(buffer, 0, length);
    if (!reader->session) {
        esp_err_t result = sv_mic_pcm_open(SV_MIC_PCM_USB, &reader->session);
        if (result != ESP_OK) {
            if (result == ESP_ERR_INVALID_STATE && !slashvibe_mic_control_runtime_is_ready()) {
                *bytes_read = length;
                return ESP_OK;
            }
            slashvibe_mic_control_note_uac_underflow();
            return result;
        }
    }

    slashvibe_mic_audio_binding_t binding = {0};
    size_t filled = 0;
    bool discontinuity = false;
    while (filled < length) {
        if (!reader->borrow.frame) {
            /* Use the same 25 ms deadline as the I2S capture driver. */
            esp_err_t result = sv_mic_pcm_take(reader->session, SV_MIC_PCM_CAPTURE_TIMEOUT_MS,
                                               &reader->borrow);
            if (result == ESP_ERR_TIMEOUT) {
                if (slashvibe_mic_control_runtime_is_ready())
                    slashvibe_mic_control_note_uac_underflow();
                break;
            }
            if (result != ESP_OK) return result;
        }
        const sv_mic_pcm_frame_t *frame = reader->borrow.frame;
        if (!slashvibe_mic_control_audio_frame_is_current(frame)) {
            esp_err_t result = release_frame(reader);
            if (result != ESP_OK) return result;
            discontinuity = true;
            break;
        }
        if (!slashvibe_mic_audio_binding_accept(&binding, frame->connection_epoch,
                                                frame->route_revision, frame->route_generation)) {
            /* Keep the first frame of the new route for the next request. */
            discontinuity = true;
            break;
        }
        size_t count = sizeof(frame->samples) - reader->offset;
        if (count > length - filled) count = length - filled;
        memcpy(buffer + filled, (const uint8_t *)frame->samples + reader->offset, count);
        filled += count;
        reader->offset += count;
        if (reader->offset == sizeof(frame->samples)) {
            esp_err_t result = release_frame(reader);
            if (result != ESP_OK) return result;
        }
    }
    if (!discontinuity && binding.locked) {
        if (slashvibe_mic_control_audio_packet_begin(&binding, 1))
            slashvibe_mic_control_audio_packet_end();
        else
            discontinuity = true;
    }
    if (discontinuity) {
        memset(buffer, 0, length);
        slashvibe_mic_control_note_uac_discontinuity();
    }
    *bytes_read = length;
    return ESP_OK;
}
