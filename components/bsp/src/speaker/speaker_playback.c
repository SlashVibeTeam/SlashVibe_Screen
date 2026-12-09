#include "speaker_internal.h"

#include "esp_attr.h"
#include "esp_timer.h"
#include <string.h>

/* The speaker operation lock owns this CPU-side staging block during each write. */
static EXT_RAM_BSS_ATTR int16_t s_speaker_stereo[SV_SPEAKER_DMA_FRAMES * 2];
static atomic_uint s_speaker_volume_bps = SV_SPEAKER_VOLUME_MAX_BPS;

esp_err_t sv_speaker_set_volume_bps(uint16_t volume_bps)
{
    if (volume_bps > SV_SPEAKER_VOLUME_MAX_BPS) {
        return ESP_ERR_INVALID_ARG;
    }
    atomic_store_explicit(&s_speaker_volume_bps, volume_bps, memory_order_relaxed);
    return ESP_OK;
}

uint16_t sv_speaker_get_volume_bps(void)
{
    return (uint16_t)atomic_load_explicit(&s_speaker_volume_bps, memory_order_relaxed);
}

static const int16_t *prepare_stereo(const int16_t *pcm, size_t count,
                                     uint8_t channels, uint16_t volume_bps)
{
    if (channels == 2 && volume_bps == SV_SPEAKER_VOLUME_MAX_BPS) {
        return pcm;
    }
    if (volume_bps == 0) {
        memset(s_speaker_stereo, 0, count * 2 * sizeof(*s_speaker_stereo));
        return s_speaker_stereo;
    }

    for (size_t i = 0; i < count; ++i) {
        const int16_t left = pcm[i * channels];
        const int16_t right = pcm[i * channels + channels - 1];
        s_speaker_stereo[2 * i] = (int16_t)((int32_t)left * volume_bps / SV_SPEAKER_VOLUME_MAX_BPS);
        s_speaker_stereo[2 * i + 1] = (int16_t)((int32_t)right * volume_bps / SV_SPEAKER_VOLUME_MAX_BPS);
    }
    return s_speaker_stereo;
}

static void record_refill(void)
{
    const int64_t now = esp_timer_get_time();
    if (sv_speaker_state.has_audio) {
        const int64_t elapsed = now - sv_speaker_state.last_refill_us;
        const unsigned gap = elapsed > UINT32_MAX ? UINT32_MAX : (unsigned)elapsed;
        if (gap > atomic_load_explicit(&sv_speaker_state.max_refill_gap_us, memory_order_relaxed)) {
            atomic_store_explicit(&sv_speaker_state.max_refill_gap_us, gap, memory_order_relaxed);
        }
    }
    sv_speaker_state.last_refill_us = now;
    sv_speaker_state.has_audio = true;
    sv_speaker_state.sent_at_write = atomic_load_explicit(&sv_speaker_state.sent, memory_order_relaxed);
}

esp_err_t sv_speaker_begin(const sv_speaker_format_t *format, uint32_t timeout_ms,
                           sv_speaker_session_t *session)
{
    if(!format || !session || timeout_ms == UINT32_MAX) return ESP_ERR_INVALID_ARG;
    if(format->bits_per_sample != 16 || (format->channels != 1 && format->channels != 2) ||
       format->rate_hz < 8000 || format->rate_hz > 48000) return ESP_ERR_NOT_SUPPORTED;
    int64_t deadline;
    esp_err_t result = sv_speaker_lock(timeout_ms, &deadline);
    if(result != ESP_OK) return result;
    while(sv_speaker_state.session) {
        sv_speaker_unlock(ESP_ERR_NOT_FINISHED);
        if(!timeout_ms) return ESP_ERR_NOT_FINISHED;
        if(!sv_speaker_wait(deadline)) return ESP_ERR_TIMEOUT;
        int64_t unused;
        result = sv_speaker_lock(0, &unused);
        while(result == ESP_ERR_NOT_FINISHED && sv_speaker_wait(deadline))
            result = sv_speaker_lock(0, &unused);
        if(result != ESP_OK) return ESP_ERR_TIMEOUT;
    }
    if(!sv_speaker_state.ready || sv_speaker_state.generation == UINT64_MAX) {
        result = ESP_ERR_INVALID_STATE;
    } else {
        result = sv_speaker_hw_start(format->rate_hz);
        if(result == ESP_OK) {
            sv_speaker_state.format = *format;
            sv_speaker_state.has_audio = false;
            sv_speaker_state.last_refill_us = 0;
            sv_speaker_state.stopping = false;
            sv_speaker_state.session = ++sv_speaker_state.generation;
            *session = sv_speaker_state.session;
        }
    }
    sv_speaker_unlock(result);
    return result;
}

esp_err_t sv_speaker_write(sv_speaker_session_t session, const int16_t *pcm, size_t frames,
                           uint32_t timeout_ms, size_t *written_frames)
{
    return sv_speaker_write_observed(session, pcm, frames, timeout_ms, written_frames, NULL);
}

esp_err_t sv_speaker_write_observed(sv_speaker_session_t session, const int16_t *pcm,
                                    size_t frames, uint32_t timeout_ms, size_t *written_frames,
                                    sv_speaker_write_diag_t *diag)
{
    if(diag) *diag = (sv_speaker_write_diag_t){0};
    if(!written_frames) return ESP_ERR_INVALID_ARG;
    *written_frames = 0;
    if(!session || !pcm || !frames || timeout_ms == UINT32_MAX ||
       frames > SIZE_MAX / (2 * sizeof(int16_t)))
        return ESP_ERR_INVALID_ARG;
    int64_t deadline;
    esp_err_t result = sv_speaker_lock(timeout_ms, &deadline);
    const int64_t started_us = deadline - (int64_t)timeout_ms * 1000;
    if(diag) {
        diag->lock_us = (uint32_t)(esp_timer_get_time() - started_us);
        if(result == ESP_ERR_TIMEOUT) {
            diag->stage = SV_SPEAKER_TIMEOUT_LOCK;
            diag->elapsed_us = diag->lock_us;
        }
    }
    if(result != ESP_OK) return result;
    const unsigned sent_at_start = diag ? atomic_load_explicit(&sv_speaker_state.sent, memory_order_relaxed) : 0;
    if(session != sv_speaker_state.session || !sv_speaker_state.enabled || sv_speaker_state.stopping) {
        sv_speaker_unlock(ESP_ERR_INVALID_STATE);
        return ESP_ERR_INVALID_STATE;
    }
    size_t total_bytes = 0;
    const size_t frame_bytes = 2 * sizeof(int16_t);
    const size_t target_bytes = frames * frame_bytes;
    while(total_bytes < target_bytes) {
        const size_t offset = total_bytes / frame_bytes;
        size_t count = frames - offset;
        if(count > SV_SPEAKER_DMA_FRAMES) count = SV_SPEAKER_DMA_FRAMES;
        const uint8_t channels = sv_speaker_state.format.channels;
        const int16_t *source = prepare_stereo(pcm + offset * channels, count, channels,
                                               sv_speaker_get_volume_bps());
        const size_t requested_bytes = count * frame_bytes;
        size_t bytes = 0;
        result = i2s_channel_write(sv_speaker_state.channel, source,
                                   requested_bytes, &bytes, 0);
        if (bytes) {
            record_refill();
        }
        if (result == ESP_ERR_TIMEOUT && bytes % frame_bytes == 0 && bytes < requested_bytes) {
            if (diag) ++diag->dma_waits;
            const int64_t remaining_us = deadline - esp_timer_get_time();
            if (timeout_ms && remaining_us >= 1000) {
                /* The operation lock keeps the SDK write semaphore uncontended.
                 * This suffix fits in one DMA block, so the driver waits at most
                 * once for its ISR to return a writable buffer. */
                size_t ready_bytes = 0;
                result = i2s_channel_write(sv_speaker_state.channel,
                                           source + bytes / sizeof(*source),
                                           requested_bytes - bytes, &ready_bytes,
                                           (uint32_t)(remaining_us / 1000));
                if (ready_bytes) {
                    record_refill();
                }
                bytes += ready_bytes;
            }
        }
        total_bytes += bytes;
        if(bytes % frame_bytes) {
            sv_speaker_state.stopping = true;
            result = ESP_ERR_INVALID_SIZE;
            break;
        }
        if(result != ESP_OK && result != ESP_ERR_TIMEOUT) break;
        if(total_bytes == target_bytes) { result = ESP_OK; break; }
        if(result == ESP_ERR_TIMEOUT) break;
        if(timeout_ms && esp_timer_get_time() >= deadline) {
            result = ESP_ERR_TIMEOUT;
            break;
        }
    }
    *written_frames = total_bytes / frame_bytes;
    if(diag && result == ESP_ERR_TIMEOUT) {
        diag->stage = SV_SPEAKER_TIMEOUT_DMA;
        diag->elapsed_us = (uint32_t)(esp_timer_get_time() - started_us);
        diag->dma_completions = atomic_load_explicit(&sv_speaker_state.sent, memory_order_relaxed) - sent_at_start;
    }
    sv_speaker_unlock(result);
    return result;
}

void sv_speaker_tx_timing(uint32_t *max_refill_gap_us, uint32_t *queue_overflows)
{
    *max_refill_gap_us = atomic_load_explicit(&sv_speaker_state.max_refill_gap_us, memory_order_relaxed);
    *queue_overflows = atomic_load_explicit(&sv_speaker_state.tx_queue_overflows, memory_order_relaxed);
}

static esp_err_t stop(sv_speaker_session_t session, uint32_t timeout_ms, bool drain)
{
    if(!session) return ESP_ERR_INVALID_ARG;
    int64_t deadline;
    esp_err_t result = sv_speaker_lock(timeout_ms, &deadline);
    if(result != ESP_OK) return result;
    if(session != sv_speaker_state.session) {
        sv_speaker_unlock(ESP_ERR_INVALID_STATE);
        return ESP_ERR_INVALID_STATE;
    }
    sv_speaker_state.stopping = true;
    if(drain && sv_speaker_state.has_audio) {
        /* One complete DMA ring plus its current descriptor covers the final
         * copied samples. Counting ISR completions also detects a stalled DMA. */
        while((unsigned)(atomic_load_explicit(&sv_speaker_state.sent, memory_order_relaxed) -
                         sv_speaker_state.sent_at_write) <= SV_SPEAKER_DMA_DESCRIPTORS) {
            if(!sv_speaker_wait(deadline)) { result = ESP_ERR_TIMEOUT; break; }
        }
    }
    esp_err_t stopped = sv_speaker_hw_stop();
    if(stopped == ESP_OK) {
        sv_speaker_state.session = 0;
        sv_speaker_state.has_audio = false;
    } else result = stopped;
    sv_speaker_unlock(result);
    return result;
}

esp_err_t sv_speaker_end(sv_speaker_session_t session, uint32_t timeout_ms)
{
    return stop(session, timeout_ms, true);
}

esp_err_t sv_speaker_abort(sv_speaker_session_t session)
{
    return stop(session, 0, false);
}
