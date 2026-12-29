#include "uac_pcm_reader.h"

#include "pcm_pool.h"
#include "slashvibe_mic_control_runtime.h"
#include "esp_timer.h"

#include <string.h>

/* Two 5 ms capture frames per USB batch plus one frame of scheduling margin.
 * Once this budget expires only already queued PCM may be consumed. */
#define UAC_BATCH_WAIT_MS (3u * SV_MIC_PCM_FRAME_MS)
#define UAC_RETRY_US 1000000

static uint32_t remaining_ms(int64_t deadline_us)
{
    const int64_t remaining = deadline_us - esp_timer_get_time();
    return remaining > 0 ? (uint32_t)((remaining + 999) / 1000) : 0;
}

static esp_err_t open_reader(sv_uac_pcm_reader_t *reader)
{
    esp_err_t result = sv_mic_pcm_open(SV_MIC_PCM_USB, &reader->session);
    if (result == ESP_ERR_INVALID_STATE && slashvibe_mic_control_runtime_is_ready() &&
        esp_timer_get_time() >= reader->retry_after_us) {
        reader->retry_after_us = esp_timer_get_time() + UAC_RETRY_US;
        result = slashvibe_mic_control_audio_start();
        if (result == ESP_OK) {
            result = sv_mic_pcm_open(SV_MIC_PCM_USB, &reader->session);
        }
    }
    return result;
}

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

esp_err_t sv_uac_pcm_close(sv_uac_pcm_reader_t *reader, bool resume_live)
{
    if (!reader) return ESP_ERR_INVALID_ARG;
    reader->resume_live = resume_live;
    esp_err_t result = release_frame(reader);
    if (result != ESP_OK || !reader->session) return result;
    result = sv_mic_pcm_close(reader->session);
    if (result == ESP_OK) {
        reader->session = 0;
        reader->last_sequence = 0;
    }
    return result;
}

esp_err_t sv_uac_pcm_read(sv_uac_pcm_reader_t *reader, uint8_t *buffer,
                          size_t length, size_t *bytes_read, bool maintenance)
{
    if (!bytes_read) return ESP_ERR_INVALID_ARG;
    *bytes_read = 0;
    if (!reader || !buffer || length == 0 || length % sizeof(int16_t))
        return ESP_ERR_INVALID_ARG;
    memset(buffer, 0, length);
    /* The host still owns Alt 1 during maintenance. Release PCM but keep
     * supplying silence so a cancelled update needs no USB renegotiation. */
    if (maintenance || (reader->resume_live && reader->session)) {
        esp_err_t result = sv_uac_pcm_close(reader, true);
        if (result != ESP_OK) {
            return result;
        }
        if (maintenance) {
            slashvibe_mic_control_note_uac_zero_samples(length / sizeof(int16_t));
            *bytes_read = length;
            return ESP_OK;
        }
    }
    if (!reader->session) {
        esp_err_t result = open_reader(reader);
        if (result != ESP_OK) {
            if (result == ESP_ERR_INVALID_STATE && !slashvibe_mic_control_runtime_is_ready()) {
                slashvibe_mic_control_note_uac_zero_samples(length / sizeof(int16_t));
                *bytes_read = length;
                return ESP_OK;
            }
            slashvibe_mic_control_note_uac_underflow();
            return result;
        }
        if (reader->resume_live) {
            sv_mic_pcm_pool_discard_preroll();
            reader->resume_live = false;
        }
    }

    slashvibe_mic_audio_binding_t binding = {0};
    const int64_t deadline_us = esp_timer_get_time() + UAC_BATCH_WAIT_MS * 1000;
    size_t filled = 0;
    bool discontinuity = false;
    while (filled < length) {
        if (!reader->borrow.frame) {
            esp_err_t result = sv_mic_pcm_take(reader->session, remaining_ms(deadline_us),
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
        if (!reader->offset) {
            const uint32_t previous = reader->last_sequence;
            const uint32_t expected = previous == UINT32_MAX ? 1u : previous + 1u;
            if (previous && ((frame->flags & 1u) || frame->frame_sequence != expected)) {
                slashvibe_mic_control_note_uac_discontinuity();
                if (filled) {
                    /* Retain the new frame and pad only the current batch's tail. */
                    reader->last_sequence = 0;
                    break;
                }
            }
            reader->last_sequence = frame->frame_sequence;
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
        const uint32_t wait_ms = remaining_ms(deadline_us) ? 1u : 0u;
        if (slashvibe_mic_control_audio_packet_begin(&binding, wait_ms)) {
            slashvibe_mic_control_audio_packet_end();
        } else {
            discontinuity = true;
        }
    }
    if (discontinuity) {
        memset(buffer, 0, length);
        filled = 0;
        reader->last_sequence = 0;
        slashvibe_mic_control_note_uac_discontinuity();
    }
    if (filled < length) {
        slashvibe_mic_control_note_uac_zero_samples((length - filled) / sizeof(int16_t));
    }
    *bytes_read = length;
    return ESP_OK;
}
