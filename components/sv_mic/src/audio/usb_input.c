#include "sdkconfig.h"
#include "usb_mic_input.h"

#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
#include <math.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "bsp/speaker_playback.h"
#include "bsp/usb_descriptors.h"
#include "uac_pcm_reader.h"
#include "uac_speaker_batch.h"
#include "usb_device_uac.h"

_Static_assert(CONFIG_UAC_SAMPLE_RATE == SV_MIC_PCM_RATE_HZ &&
               CONFIG_UAC_BYTES_PER_SAMPLE == sizeof(int16_t) &&
               CONFIG_UAC_BIT_RESOLUTION == 16 && CONFIG_UAC_MIC_CHANNEL_NUM == 1 &&
               CONFIG_UAC_SPEAKER_CHANNEL_NUM <= 1, "SV Mic requires 32 kHz mono S16");
static sv_uac_pcm_reader_t reader;
static bool (*maintenance)(void);

#if CONFIG_UAC_SPEAKER_CHANNEL_NUM
/* This lease belongs to the UAC speaker task. The existing BSP arbitrates I2S. */
static atomic_uint speaker_full_batches;
static atomic_uint speaker_short_batches;
static atomic_uint speaker_retries;
static atomic_uint speaker_recovered;
static sv_speaker_session_t speaker;
static uint32_t s_speaker_rate_hz;
static atomic_bool speaker_muted;
static atomic_int speaker_gain = 32768;
static atomic_uint speaker_received;
static atomic_uint speaker_written;
static atomic_uint speaker_peak;
static atomic_uint speaker_errors;
static atomic_int speaker_last_error;
static portMUX_TYPE speaker_diag_lock = portMUX_INITIALIZER_UNLOCKED;
static sv_speaker_write_diag_t last_timeout;
static uint32_t timeout_requested;
static uint32_t timeout_written;

static esp_err_t playback_result(esp_err_t result)
{
    if(result != ESP_OK) {
        atomic_fetch_add(&speaker_errors, 1);
        atomic_store(&speaker_last_error, result);
    }
    return result;
}

static void close_speaker(void *ctx)
{
    (void)ctx;
    if(speaker && sv_speaker_abort(speaker) == ESP_OK) speaker = 0;
}

static bool batch_current(void)
{
    return !maintenance() && uac_device_spk_batch_current();
}

static esp_err_t output(uint8_t *buffer, size_t bytes, void *ctx)
{
    if(maintenance()) {
        close_speaker(ctx);
        return ESP_ERR_INVALID_STATE;
    }
    int16_t *pcm = (int16_t *)buffer;
    const size_t frames = bytes / sizeof(*pcm);
    if(frames == SV_SPEAKER_DMA_FRAMES) atomic_fetch_add(&speaker_full_batches, 1);
    else atomic_fetch_add(&speaker_short_batches, 1);
    unsigned peak = atomic_load(&speaker_peak);
    for(size_t i = 0; i < frames; ++i) {
        const int value = pcm[i];
        const unsigned magnitude = value < 0 ? (unsigned)-value : (unsigned)value;
        if(magnitude > peak) peak = magnitude;
    }
    atomic_store(&speaker_peak, peak);
    atomic_fetch_add(&speaker_received, (unsigned)frames);

    const uint32_t rate_hz = uac_device_spk_batch_sample_rate();
    if (!rate_hz) {
        return playback_result(ESP_ERR_INVALID_STATE);
    }
    if (speaker && rate_hz != s_speaker_rate_hz) {
        esp_err_t result = sv_speaker_abort(speaker);
        if (result != ESP_OK) {
            return playback_result(result);
        }
        speaker = 0;
    }
    if(!speaker) {
        const sv_speaker_format_t format = {
            .rate_hz = rate_hz, .channels = 1, .bits_per_sample = 16,
        };
        /* Give the previous speaker owner time to release its I2S session. */
        esp_err_t result = sv_speaker_begin(&format, 48, &speaker);
        if(result != ESP_OK) return playback_result(result);
        s_speaker_rate_hz = rate_hz;
    }
    const int gain = atomic_load(&speaker_muted) ? 0 : atomic_load(&speaker_gain);
    for(size_t i = 0; i < frames; ++i) pcm[i] = (int16_t)((pcm[i] * gain) / 32768);
    sv_uac_batch_result_t batch;
    const esp_err_t result = sv_uac_write_batch(speaker, pcm, frames, batch_current, &batch);
    if(batch.timeouts) {
        portENTER_CRITICAL(&speaker_diag_lock);
        last_timeout = batch.timeout;
        timeout_requested = (uint32_t)batch.timeout_requested;
        timeout_written = (uint32_t)batch.timeout_written;
        portEXIT_CRITICAL(&speaker_diag_lock);
        /* Keep counting timed-out attempts, including a subsequently recovered write. */
        const unsigned extra_timeouts = batch.timeouts - (result == ESP_ERR_TIMEOUT ? 1u : 0u);
        atomic_fetch_add(&speaker_errors, extra_timeouts);
        atomic_store(&speaker_last_error, ESP_ERR_TIMEOUT);
    }
    if(batch.retried) {
        atomic_fetch_add(&speaker_retries, 1);
        atomic_fetch_add(&speaker_recovered, (unsigned)batch.recovered);
    }
    atomic_fetch_add(&speaker_written, (unsigned)batch.written);
    return playback_result(result);
}

static void set_mute(uint32_t mute, void *ctx)
{
    (void)ctx;
    atomic_store(&speaker_muted, mute != 0);
}

static void set_volume(uint32_t volume, void *ctx)
{
    (void)ctx;
    const unsigned percent = volume <= 100 ? volume : 100;
    const float decibels = (float)percent / 2.0f - 50.0f;
    atomic_store(&speaker_gain, (int)(32768.0f * powf(10.0f, decibels / 20.0f)));
}
#endif


static esp_err_t input(uint8_t *buffer, size_t length, size_t *read, void *ctx)
{
    if (maintenance()) {
        *read = 0;
        uac_device_mic_reset();
        return ESP_ERR_INVALID_STATE;
    }
    return sv_uac_pcm_read(ctx, buffer, length, read);
}

static esp_err_t close_stream(void *ctx)
{
    return sv_uac_pcm_close(ctx);
}
#endif

esp_err_t usb_mic_input_start(bool (*maintenance_active)(void))
{
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    if (!maintenance_active) return ESP_ERR_INVALID_ARG;
    maintenance = maintenance_active;
    uac_device_config_t config = {
        .skip_tinyusb_init = true,
        .mic_itf_num = ITF_NUM_AUDIO_STREAMING,
#if CONFIG_UAC_SPEAKER_CHANNEL_NUM
        .spk_itf_num = ITF_NUM_AUDIO_SPEAKER,
        .output_cb = output,
        .spk_close_cb = close_speaker,
        .set_mute_cb = set_mute,
        .set_volume_cb = set_volume,
#endif
        .input_cb = input,
        .mic_close_cb = close_stream,
        .cb_ctx = &reader,
    };
    return uac_device_init(&config);
#else
    (void)maintenance_active;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}


void sv_uac_speaker_read_stats(sv_uac_speaker_stats_t *stats)
{
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE && CONFIG_UAC_SPEAKER_CHANNEL_NUM
    *stats = (sv_uac_speaker_stats_t){
        .usb_bytes = uac_device_spk_usb_bytes(),
        .fifo_need_peak = uac_device_spk_fifo_need_peak(),
        .received_frames = atomic_load(&speaker_received),
        .written_frames = atomic_load(&speaker_written),
        .peak = atomic_load(&speaker_peak),
        .errors = atomic_load(&speaker_errors),
        .last_error = atomic_load(&speaker_last_error),
    };
    stats->full_batches = atomic_load(&speaker_full_batches);
    stats->short_batches = atomic_load(&speaker_short_batches);
    stats->retries = atomic_load(&speaker_retries);
    stats->recovered = atomic_load(&speaker_recovered);
    sv_speaker_tx_timing(&stats->max_refill_gap_us, &stats->tx_queue_overflows);
    uac_device_spk_feedback_stats(&stats->feedback_packets, &stats->feedback_value);
    portENTER_CRITICAL(&speaker_diag_lock);
    stats->timeout_stage = last_timeout.stage;
    stats->timeout_requested = timeout_requested;
    stats->timeout_written = timeout_written;
    stats->timeout_lock_us = last_timeout.lock_us;
    stats->timeout_elapsed_us = last_timeout.elapsed_us;
    stats->timeout_dma_waits = last_timeout.dma_waits;
    stats->timeout_dma_completions = last_timeout.dma_completions;
    portEXIT_CRITICAL(&speaker_diag_lock);
#else
    *stats = (sv_uac_speaker_stats_t){0};
#endif
}
