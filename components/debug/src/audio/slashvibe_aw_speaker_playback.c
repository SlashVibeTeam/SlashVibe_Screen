#include "slashvibe_aw_speaker_playback.h"

#include <stdatomic.h>
#include <string.h>

#include "bsp/speaker_playback.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "slashvibe_mic_audio.h"
#include "sv_mic/sv_mic_audio.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "usb_ota_session_runtime.h"

#if CONFIG_SLASHVIBE_AW_SPEAKER_PLAYBACK_ENABLE

#define AW_SPEAKER_TASK_STACK_BYTES 4096u
#define AW_SPEAKER_TASK_PRIORITY 4u
#define AW_SPEAKER_WRITE_TIMEOUT_MS 20u

static StaticTask_t s_task_state;
static EXT_RAM_BSS_ATTR StackType_t s_task_stack[AW_SPEAKER_TASK_STACK_BYTES / sizeof(StackType_t)];
static atomic_uint s_dropped_frames;
static atomic_uint s_written_frames;
static atomic_uint s_write_errors;
static atomic_uint s_last_error;
static atomic_bool s_ready;

static void speaker_task(void *argument)
{
    (void)argument;
    sv_mic_pcm_borrow_t borrow = {0};
    sv_mic_pcm_session_t session = 0;
    sv_speaker_session_t speaker = 0;
    const sv_speaker_format_t format = {
        .rate_hz = SV_MIC_PCM_RATE_HZ, .channels = 1, .bits_per_sample = 16,
    };
    for (;;) {
        if(usb_ota_session_runtime_is_active() && speaker && sv_speaker_abort(speaker) == ESP_OK)
            speaker = 0;
        if(!session) {
            esp_err_t result = usb_ota_session_runtime_is_active() ? ESP_ERR_INVALID_STATE :
                sv_mic_pcm_open(SV_MIC_PCM_MONITOR, &session);
            if(result != ESP_OK) {
                if(speaker && sv_speaker_abort(speaker) == ESP_OK) speaker = 0;
                atomic_store(&s_last_error, (unsigned)result);
                vTaskDelay(pdMS_TO_TICKS(AW_SPEAKER_WRITE_TIMEOUT_MS));
                continue;
            }
            result = sv_mic_pcm_take(session, 0, &borrow);
            if(result == ESP_OK) {
                if(!speaker) result = sv_speaker_begin(&format, 0, &speaker);
                size_t written = 0;
                if(result == ESP_OK) result = sv_speaker_write(speaker, borrow.frame->samples,
                    SV_MIC_PCM_SAMPLES_PER_FRAME, AW_SPEAKER_WRITE_TIMEOUT_MS, &written);
                if(result == ESP_OK) atomic_fetch_add(&s_written_frames, 1u);
                else {
                    if(speaker && sv_speaker_abort(speaker) == ESP_OK) speaker = 0;
                    atomic_fetch_add(&s_write_errors, 1u);
                    atomic_fetch_add(&s_dropped_frames, 1u);
                }
            }
            atomic_store(&s_last_error, (unsigned)result);
        }
        if(borrow.frame && sv_mic_pcm_return(session, borrow) != ESP_OK) {
            atomic_store(&s_last_error, (unsigned)ESP_ERR_INVALID_STATE);
            vTaskDelay(pdMS_TO_TICKS(AW_SPEAKER_WRITE_TIMEOUT_MS));
            continue;
        }
        bool had_frame = borrow.frame != NULL;
        borrow = (sv_mic_pcm_borrow_t){0};
        (void)sv_mic_pcm_close(session);
        session = 0;
        if(!had_frame) vTaskDelay(pdMS_TO_TICKS(SLASHVIBE_MIC_AUDIO_FRAME_MS));
    }
}

esp_err_t slashvibe_aw_speaker_playback_start(void)
{
    if(atomic_load(&s_ready)) return ESP_OK;
    sv_speaker_status_t speaker;
    esp_err_t result = sv_speaker_status(&speaker);
    if(result == ESP_OK && !speaker.ready) result = ESP_ERR_INVALID_STATE;
    if(result == ESP_OK) {
        sv_mic_capture_stats_t capture;
        result = sv_mic_capture_stats(&capture);
    }
    if(result != ESP_OK) {
        atomic_store(&s_last_error, (unsigned)result);
        return result;
    }
    atomic_store(&s_last_error, (unsigned)ESP_OK);
    if(xTaskCreateStatic(speaker_task, "aw_speaker", AW_SPEAKER_TASK_STACK_BYTES,
                         NULL, AW_SPEAKER_TASK_PRIORITY, s_task_stack, &s_task_state) == NULL) {
        atomic_store(&s_last_error, (unsigned)ESP_ERR_NO_MEM);
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&s_ready, true);
    return ESP_OK;
}

void slashvibe_aw_speaker_playback_get_stats(slashvibe_aw_speaker_stats_t *stats)
{
    if (stats == NULL) return;
    stats->ready = atomic_load(&s_ready);
    stats->frames = atomic_load(&s_written_frames);
    stats->dropped = atomic_load(&s_dropped_frames);
    stats->write_errors = atomic_load(&s_write_errors);
    stats->last_error = atomic_load(&s_last_error);
}

#else

esp_err_t slashvibe_aw_speaker_playback_start(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

void slashvibe_aw_speaker_playback_get_stats(slashvibe_aw_speaker_stats_t *stats)
{
    if (stats != NULL) memset(stats, 0, sizeof(*stats));
}

#endif
