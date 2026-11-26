#include "checks.h"
#include "deadline.h"
#include "sv_mic/sv_mic_audio.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "bsp/speaker_playback.h"

/* Only accessible by the fast-checking backend. If the return fails, the occupied borrowing credentials should not be lost. */
static sv_mic_pcm_session_t pcm_session;
static sv_mic_pcm_borrow_t pcm_borrow;
static sv_speaker_session_t speaker_session;

esp_err_t sv_smoke_audio_cleanup(void)
{
    esp_err_t result;
    if(pcm_borrow.frame) {
        result = sv_mic_pcm_return(pcm_session, pcm_borrow);
        if(result != ESP_OK) return result;
        pcm_borrow = (sv_mic_pcm_borrow_t){0};
    }
    if(pcm_session) {
        result = sv_mic_pcm_close(pcm_session);
        if(result != ESP_OK) return result;
        pcm_session = 0;
    }
    if(speaker_session) {
        sv_speaker_status_t status;
        result = sv_speaker_status(&status);
        if(result != ESP_OK) return result;
        if(status.active_session == speaker_session) {
            result = sv_speaker_abort(speaker_session);
            if(result != ESP_OK) return result;
        }
        speaker_session = 0;
    }
    return ESP_OK;
}

static esp_err_t finish(esp_err_t result, sv_smoke_result_t *out)
{
    out->cleanup_error = sv_smoke_audio_cleanup();
    return result == ESP_OK ? out->cleanup_error : result;
}

esp_err_t sv_smoke_pcm_check(int64_t deadline_us, sv_smoke_result_t *out)
{
    *out = (sv_smoke_result_t){.expected_count = 2};
    esp_err_t result = sv_smoke_audio_cleanup();
    if(result != ESP_OK) { out->cleanup_error = result; return result; }
    if(!sv_smoke_remaining_ms(deadline_us)) return ESP_ERR_TIMEOUT;
    result = sv_mic_pcm_open(SV_MIC_PCM_APPLICATION, &pcm_session);
    if(result != ESP_OK) return result;

    sv_mic_pcm_session_t competing = 0;
    result = sv_mic_pcm_open(SV_MIC_PCM_APPLICATION, &competing);
    if(result != ESP_ERR_NOT_FINISHED) {
        if(result == ESP_OK) (void)sv_mic_pcm_close(competing);
        return finish(ESP_FAIL, out);
    }
    sv_mic_capture_stats_t stats;
    result = sv_mic_capture_stats(&stats);
    if(result != ESP_OK) return finish(result, out);
    if(stats.pcm_rate_hz != SV_MIC_PCM_RATE_HZ) return finish(ESP_FAIL, out);

    uint32_t route_revision = 0, route_generation = 0;
    for(unsigned i = 0; i < 2; ++i) {
        uint32_t remaining = sv_smoke_remaining_ms(deadline_us);
        if(!remaining) return finish(ESP_ERR_TIMEOUT, out);
        result = sv_mic_pcm_take(pcm_session, remaining, &pcm_borrow);
        if(result != ESP_OK) return finish(result, out);
        const sv_mic_pcm_frame_t *frame = pcm_borrow.frame;
        ++out->count;
        if(i == 0) {
            out->epoch = frame->connection_epoch;
            out->first_sequence = frame->frame_sequence;
            route_revision = frame->route_revision;
            route_generation = frame->route_generation;
            if(!out->epoch) return finish(ESP_FAIL, out);
        } else {
            uint32_t delta = frame->frame_sequence - out->first_sequence;
            if(frame->connection_epoch != out->epoch || frame->route_revision != route_revision ||
               frame->route_generation != route_generation || !delta || delta >= UINT32_C(0x80000000))
                return finish(ESP_FAIL, out);
        }
        out->last_sequence = frame->frame_sequence;
        result = sv_mic_pcm_return(pcm_session, pcm_borrow);
        if(result != ESP_OK) { out->cleanup_error = result; return result; }
        pcm_borrow = (sv_mic_pcm_borrow_t){0};
        if(i == 0) {
            out->level = sv_mic_audio_level();
            if(!(out->level >= 0 && out->level <= 1)) return finish(ESP_FAIL, out);
        }
    }
    result = sv_smoke_audio_cleanup();
    if(result != ESP_OK) { out->cleanup_error = result; return result; }
    if(!sv_smoke_remaining_ms(deadline_us)) return ESP_ERR_TIMEOUT;
    result = sv_mic_pcm_open(SV_MIC_PCM_APPLICATION, &pcm_session);
    return finish(result, out);
}

esp_err_t sv_smoke_speaker_check(int64_t deadline_us, sv_smoke_result_t *out)
{
    /* A short 1 kHz tone at 32 kHz, with a peak of 1024; 50 writes, totaling 1600 mono frames. */
    static const int16_t wave[32] = {
        0,200,392,569,724,851,946,1004,1024,1004,946,851,724,569,392,200,
        0,-200,-392,-569,-724,-851,-946,-1004,-1024,-1004,-946,-851,-724,-569,-392,-200
    };
    *out = (sv_smoke_result_t){.expected_count = 1600};
    esp_err_t result = sv_smoke_audio_cleanup();
    if(result != ESP_OK) { out->cleanup_error = result; return result; }
    if(!sv_smoke_remaining_ms(deadline_us)) return ESP_ERR_TIMEOUT;
    const sv_speaker_format_t format = {.rate_hz = 32000, .channels = 1, .bits_per_sample = 16};
    result = sv_speaker_begin(&format, 0, &speaker_session);
    if(result != ESP_OK) return result;
    for(unsigned i = 0; i < 50; ++i) {
        uint32_t remaining = sv_smoke_remaining_ms(deadline_us);
        if(!remaining) return finish(ESP_ERR_TIMEOUT, out);
        size_t written = 0;
        result = sv_speaker_write(speaker_session, wave, 32, remaining, &written);
        out->count += written;
        if(result != ESP_OK) return finish(result, out);
        if(written != 32) return finish(ESP_FAIL, out);
    }
    sv_speaker_session_t finished_session = speaker_session;
    result = sv_speaker_end(speaker_session, sv_smoke_remaining_ms(deadline_us));
    if(result == ESP_OK) speaker_session = 0;
    result = finish(result, out);
    if(result != ESP_OK) return result;
    sv_speaker_status_t status;
    result = sv_speaker_status(&status);
    if(result != ESP_OK) return result;
    return status.ready && status.active_session != finished_session ? ESP_OK : ESP_FAIL;
}
