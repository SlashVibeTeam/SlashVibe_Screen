#include "sdkconfig.h"
#if CONFIG_DEBUG_LOG_ENABLE
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG
#endif

#include "feedback_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "bsp/speaker_playback.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "slashvibe_audio_feedback_queue.h"
#include "slashvibe_sound_assets.h"
#include "slashvibe_builtin_sounds.h"

static const char *TAG = "audio_diag";

static sv_speaker_session_t s_speaker_session;
static uint32_t s_speaker_rate;
static portMUX_TYPE s_audio_feedback_mux = portMUX_INITIALIZER_UNLOCKED;
static sv_audio_feedback_queue_t s_audio_feedback_queue;
static TaskHandle_t s_audio_task;
static bool s_audio_init_in_progress;
static StaticTask_t s_audio_task_buffer;
static EXT_RAM_BSS_ATTR StackType_t s_audio_task_stack[
    AUDIO_DIAG_ASYNC_TASK_STACK_BYTES / sizeof(StackType_t)];
static StaticSemaphore_t s_audio_backend_mutex_buffer;
static SemaphoreHandle_t s_audio_backend_mutex;
static bool s_audio_force_off_requested;

_Static_assert(sizeof(s_audio_task_stack) == AUDIO_DIAG_ASYNC_TASK_STACK_BYTES,
               "audio task stack must retain its 4 KiB byte capacity");

typedef struct {
    uint32_t session, binding, round;
    sv_feedback_cue_t cue;
} recording_cue_t;

static recording_cue_t s_recordings[SV_AUDIO_FEEDBACK_QUEUE_CAPACITY];
static size_t s_recording_count;
static sv_sound_feedback_platform_t s_platform;

esp_err_t sv_sound_feedback_set_platform(const sv_sound_feedback_platform_t *platform)
{
    if(!platform) return ESP_ERR_INVALID_ARG;
#if CONFIG_DEBUG_LOG_ENABLE
    esp_log_level_set(TAG, ESP_LOG_DEBUG);
#endif
    portENTER_CRITICAL(&s_audio_feedback_mux);
    bool same = s_platform.suppression == platform->suppression &&
                s_platform.recording_allowed == platform->recording_allowed;
    esp_err_t result = ESP_OK;
    if(s_audio_task || s_audio_init_in_progress) result = same ? ESP_OK : ESP_ERR_INVALID_STATE;
    else s_platform = *platform;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    return result;
}

sv_feedback_suppression_t sv_sound_feedback_suppression_read(void)
{
    return s_platform.suppression ? s_platform.suppression() : (sv_feedback_suppression_t){0};
}

#if CONFIG_DEBUG_LOG_ENABLE
#define sound_diag(...) ESP_LOGD(TAG, __VA_ARGS__)
#define sound_failure(...) ESP_LOGW(TAG, __VA_ARGS__)
#else
#define sound_diag(...) ((void)0)
#define sound_failure(...) ((void)0)
#endif

void audio_diag_speaker_finish(bool abort)
{
    if(!s_speaker_session) return;
    esp_err_t result = abort ? sv_speaker_abort(s_speaker_session) : sv_speaker_end(s_speaker_session, 100);
    sv_speaker_status_t status;
    if(result == ESP_OK || (sv_speaker_status(&status) == ESP_OK &&
                           status.active_session != s_speaker_session)) {
        s_speaker_session = 0;
        s_speaker_rate = 0;
    }
    if(result != ESP_OK) ESP_LOGW(TAG, "speaker stop failed: %s", esp_err_to_name(result));
}

static esp_err_t audio_diag_speaker_start(uint32_t rate)
{
    if(s_speaker_session && s_speaker_rate == rate) return ESP_OK;
    if(s_speaker_session) {
        audio_diag_speaker_finish(false);
        if(s_speaker_session) return ESP_ERR_INVALID_STATE;
    }
    const sv_speaker_format_t format = {.rate_hz = rate, .channels = 2, .bits_per_sample = 16};
    esp_err_t result = sv_speaker_begin(&format, 0, &s_speaker_session);
    if(result == ESP_OK) s_speaker_rate = rate;
    return result;
}

static void audio_diag_force_off_locked(void)
{
    audio_diag_speaker_finish(true);
}

bool audio_diag_should_abort(void)
{
    bool force_off;
    bool effects_enabled;
    portENTER_CRITICAL(&s_audio_feedback_mux);
    force_off = s_audio_force_off_requested;
    effects_enabled = sv_sound_effects_enabled;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    const sv_feedback_suppression_t policy = sv_sound_feedback_suppression_read();
    return force_off || !effects_enabled || sv_feedback_suppression_is_active(&policy);
}

static void audio_diag_apply_deferred_force_off_locked(void)
{
    bool force_off;
    portENTER_CRITICAL(&s_audio_feedback_mux);
    force_off = s_audio_force_off_requested;
    s_audio_force_off_requested = false;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(force_off) audio_diag_force_off_locked();
}

esp_err_t board_audio_diag_apply_preferences_runtime(bool effects_enabled,
                                                     bool startup_enabled,
                                                     size_t startup_preset)
{
    if(startup_preset >= board_audio_diag_startup_preset_count()) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&s_audio_feedback_mux);
    sv_sound_effects_enabled = effects_enabled;
    sv_sound_startup_enabled = startup_enabled;
    sv_sound_startup_preset = (board_audio_diag_startup_preset_t)startup_preset;
    if(!effects_enabled) {
        sv_audio_feedback_queue_init(&s_audio_feedback_queue);
        s_recording_count = 0;
        s_audio_force_off_requested = true;
    }
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(!effects_enabled) board_audio_diag_force_off();
    return ESP_OK;
}

void board_audio_diag_force_off(void)
{
    portENTER_CRITICAL(&s_audio_feedback_mux);
    s_audio_force_off_requested = true;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(s_audio_backend_mutex == NULL ||
       xSemaphoreTake(s_audio_backend_mutex, 0) != pdTRUE) return;
    audio_diag_force_off_locked();
    portENTER_CRITICAL(&s_audio_feedback_mux);
    s_audio_force_off_requested = false;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    (void)xSemaphoreGive(s_audio_backend_mutex);
}

esp_err_t board_audio_diag_prepare(void)
{
#if AUDIO_DIAG_ENABLE
    return sv_speaker_init();
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t board_audio_diag_start(void)
{
#if !AUDIO_DIAG_ENABLE
    audio_diag_force_off_locked();
    ESP_LOGW(TAG, "speaker diagnostic disabled");
    return ESP_ERR_NOT_SUPPORTED;
#else
    ESP_RETURN_ON_ERROR(board_audio_diag_prepare(), TAG, "I2S TX prepare failed");
    return audio_diag_speaker_start(AUDIO_DIAG_SAMPLE_RATE);
#endif
}

esp_err_t audio_diag_write_samples(const int16_t *samples, size_t bytes)
{
    size_t frames_written = 0;
    esp_err_t result = sv_speaker_write(s_speaker_session, samples,
                                       bytes / (AUDIO_DIAG_CHANNELS * sizeof(int16_t)),
                                       100, &frames_written);
    size_t written = frames_written * AUDIO_DIAG_CHANNELS * sizeof(int16_t);
    return result == ESP_OK && written != bytes ? ESP_ERR_INVALID_SIZE : result;
}

static esp_err_t audio_diag_set_sample_rate(uint32_t sample_rate)
{
    return audio_diag_speaker_start(sample_rate);
}

static bool audio_diag_play_asset(sv_sound_asset_slot_t slot)
{
    size_t asset_length = 0U;
    if(!sv_sound_asset_info(slot, &asset_length) || asset_length == 0U ||
       (asset_length & 1U) != 0U || board_audio_diag_start() != ESP_OK ||
       audio_diag_set_sample_rate(SV_SOUND_ASSET_SAMPLE_RATE_HZ) != ESP_OK) {
        return false;
    }

    int16_t mono[AUDIO_DIAG_CHUNK_FRAMES];
    int16_t stereo[AUDIO_DIAG_CHUNK_FRAMES * AUDIO_DIAG_CHANNELS];
    size_t offset = 0U;
    bool completed = true;
    while(offset < asset_length && !audio_diag_should_abort()) {
        size_t bytes = asset_length - offset;
        if(bytes > sizeof(mono)) bytes = sizeof(mono);
        esp_err_t result = sv_sound_asset_read(slot, offset, mono, bytes);
        if(result != ESP_OK) {
            sound_failure("SVDBG:AUDIO asset_read_failed slot=%u offset=%u total_bytes=%u error=%s",
                                   (unsigned)slot, (unsigned)offset, (unsigned)asset_length, esp_err_to_name(result));
            completed = false;
            break;
        }
        size_t samples = bytes / sizeof(mono[0]);
        for(size_t index = 0U; index < samples; ++index) {
            stereo[index * 2U] = mono[index];
            stereo[index * 2U + 1U] = mono[index];
        }
        result = audio_diag_write_samples(
            stereo, samples * AUDIO_DIAG_CHANNELS * sizeof(stereo[0]));
        if(result != ESP_OK) {
            sound_failure("SVDBG:AUDIO asset_write_failed slot=%u offset=%u total_bytes=%u error=%s",
                                   (unsigned)slot, (unsigned)offset, (unsigned)asset_length, esp_err_to_name(result));
            completed = false;
            break;
        }
        offset += bytes;
    }
    if(offset != asset_length) {
        completed = false;
        sound_diag("SVDBG:AUDIO asset_incomplete slot=%u played_bytes=%u total_bytes=%u",
                   (unsigned)slot, (unsigned)offset, (unsigned)asset_length);
    }
    memset(stereo, 0, sizeof(stereo));
    (void)audio_diag_write_samples(stereo, sizeof(stereo));
    return completed;
}

static bool audio_diag_item_asset_slot(const sv_audio_feedback_item_t *item,
                                       sv_sound_asset_slot_t *slot)
{
    if(item == NULL || slot == NULL) return false;
    if(item->kind == SV_AUDIO_FEEDBACK_ITEM_SEMANTIC) {
        switch((sv_feedback_cue_t)item->identity) {
        case SV_FEEDBACK_ATTENTION:
            *slot = SV_SOUND_ASSET_ATTENTION;
            return true;
        case SV_FEEDBACK_READY:
        case SV_FEEDBACK_CONFIRM:
            *slot = SV_SOUND_ASSET_READY;
            return true;
        case SV_FEEDBACK_ERROR:
            *slot = SV_SOUND_ASSET_ERROR;
            return true;
        default:
            return false;
        }
    }
    switch((board_audio_diag_code_t)item->identity) {
    case BOARD_AUDIO_DIAG_BOOT:
        *slot = SV_SOUND_ASSET_STARTUP;
        return true;
    case BOARD_AUDIO_DIAG_USB_READY:
    case BOARD_AUDIO_DIAG_PATTERN_SUBMITTED:
        *slot = SV_SOUND_ASSET_READY;
        return true;
    case BOARD_AUDIO_DIAG_ERROR:
        *slot = SV_SOUND_ASSET_ERROR;
        return true;
    default:
        return false;
    }
}

static bool builtin_should_abort(const recording_cue_t *recording)
{
    if(!recording) return audio_diag_should_abort();
    portENTER_CRITICAL(&s_audio_feedback_mux);
    bool disabled = s_audio_force_off_requested || !sv_sound_effects_enabled;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    return disabled || !s_platform.recording_allowed(recording->session, recording->binding);
}

static void audio_diag_play_builtin(const int16_t *mono, size_t sample_count, const recording_cue_t *recording)
{
    if(builtin_should_abort(recording)) return;
    esp_err_t result = recording ? board_audio_diag_prepare() : board_audio_diag_start();
    if(result == ESP_OK) result = audio_diag_set_sample_rate(SV_SOUND_ASSET_SAMPLE_RATE_HZ);
    if(result != ESP_OK) {
        sound_failure("SVDBG:AUDIO builtin_start_failed error=%s", esp_err_to_name(result));
        /* The startup process may have already activated the amplifier; the caller holds the backend lock, and it must be closed if it fails. */
        audio_diag_force_off_locked();
        return;
    }

    int16_t stereo[AUDIO_DIAG_CHUNK_FRAMES * AUDIO_DIAG_CHANNELS];
    size_t offset = 0U;
    const TickType_t started = xTaskGetTickCount();
    while(offset < sample_count && !builtin_should_abort(recording)) {
        if((TickType_t)(xTaskGetTickCount() - started) >= pdMS_TO_TICKS(600U)) {
            result = ESP_ERR_TIMEOUT;
            break;
        }
        size_t count = sample_count - offset;
        if(count > AUDIO_DIAG_CHUNK_FRAMES) count = AUDIO_DIAG_CHUNK_FRAMES;
        for(size_t index = 0U; index < count; ++index) {
            stereo[index * 2U] = mono[offset + index];
            stereo[index * 2U + 1U] = mono[offset + index];
        }
        result = audio_diag_write_samples(stereo, count * AUDIO_DIAG_CHANNELS * sizeof(stereo[0]));
        if(result != ESP_OK) break;
        offset += count;
    }
    if(offset != sample_count) {
        if(result == ESP_OK) {
            sound_diag("SVDBG:AUDIO builtin_incomplete samples=%u total=%u interrupted",
                       (unsigned)offset, (unsigned)sample_count);
        } else {
            sound_failure("SVDBG:AUDIO builtin_incomplete samples=%u total=%u error=%s",
                          (unsigned)offset, (unsigned)sample_count, esp_err_to_name(result));
        }
    }
    if(recording && (result != ESP_OK || builtin_should_abort(recording))) {
        audio_diag_force_off_locked();
        return;
    }
    memset(stereo, 0, sizeof(stereo));
    result = audio_diag_write_samples(stereo, sizeof(stereo));
    if(result != ESP_OK) {
        sound_failure("SVDBG:AUDIO builtin_silence_failed error=%s", esp_err_to_name(result));
    }
}

static void board_audio_diag_play(const sv_audio_feedback_item_t *item)
{
    board_audio_diag_code_t code = audio_feedback_item_code(item);
    if(audio_diag_should_abort() || s_audio_backend_mutex == NULL ||
       xSemaphoreTake(s_audio_backend_mutex, pdMS_TO_TICKS(100U)) != pdTRUE) {
        sound_diag("SVDBG:AUDIO skipped kind=%u identity=%u",
                               (unsigned)item->kind, (unsigned)item->identity);
        return;
    }
    sound_diag("SVDBG:AUDIO begin kind=%u identity=%u code=%u",
                           (unsigned)item->kind, (unsigned)item->identity, (unsigned)code);
    sv_sound_asset_slot_t slot;
    size_t builtin_count = 0U;
    const int16_t *builtin = item->kind == SV_AUDIO_FEEDBACK_ITEM_SEMANTIC ?
        sv_builtin_sound_samples((sv_feedback_cue_t)item->identity, &builtin_count) : NULL;
    bool allow_custom = code != BOARD_AUDIO_DIAG_BOOT || sv_sound_startup_enabled;
    if(builtin != NULL) {
        audio_diag_play_builtin(builtin, builtin_count, NULL);
        audio_diag_speaker_finish(false);
    } else if(!allow_custom || !audio_diag_item_asset_slot(item, &slot) ||
       !audio_diag_play_asset(slot)) {
        sound_diag("SVDBG:AUDIO builtin code=%u startup_preset=%u",
                               (unsigned)code, (unsigned)sv_sound_startup_preset);
        board_audio_diag_play_locked(code);
    } else {
        audio_diag_speaker_finish(false);
    }
    audio_diag_apply_deferred_force_off_locked();
    (void)xSemaphoreGive(s_audio_backend_mutex);
    sound_diag("SVDBG:AUDIO end kind=%u identity=%u",
                           (unsigned)item->kind, (unsigned)item->identity);
}

sv_sound_feedback_result_t sv_sound_feedback_recording_transition(
    uint32_t session, uint32_t binding, uint32_t round, bool started)
{
    if(!round) return SV_SOUND_FEEDBACK_INVALID;
    if(!s_platform.recording_allowed || !s_platform.recording_allowed(session, binding))
        return SV_SOUND_FEEDBACK_SUPPRESSED;
    portENTER_CRITICAL(&s_audio_feedback_mux);
    TaskHandle_t worker = s_audio_task;
    sv_sound_feedback_result_t result;
    if(!worker) result = SV_SOUND_FEEDBACK_UNAVAILABLE;
    else if(!sv_sound_effects_enabled) result = SV_SOUND_FEEDBACK_SUPPRESSED;
    else if(s_recording_count == SV_AUDIO_FEEDBACK_QUEUE_CAPACITY) result = SV_SOUND_FEEDBACK_BUSY;
    else {
        s_recordings[s_recording_count++] = (recording_cue_t){session, binding, round,
            started ? SV_FEEDBACK_VOICE_START : SV_FEEDBACK_VOICE_STOP};
        result = SV_SOUND_FEEDBACK_QUEUED;
    }
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(result == SV_SOUND_FEEDBACK_QUEUED) xTaskNotifyGive(worker);
    return result;
}

static void board_audio_diag_worker(void *unused)
{
    (void)unused;
    for(;;) {
        sv_audio_feedback_item_t item;
        bool has_item;
        portENTER_CRITICAL(&s_audio_feedback_mux);
        recording_cue_t recording = {0};
        if(s_recording_count) {
            recording = s_recordings[0];
            --s_recording_count;
            memmove(s_recordings, s_recordings + 1, s_recording_count * sizeof(recording));
        }
        has_item = !recording.round && sv_audio_feedback_queue_take(&s_audio_feedback_queue, &item);
        portEXIT_CRITICAL(&s_audio_feedback_mux);
        if(recording.round) {
            if(xSemaphoreTake(s_audio_backend_mutex, 0) == pdTRUE) {
                size_t count;
                const int16_t *pcm = sv_builtin_sound_samples(recording.cue, &count);
                if(pcm) audio_diag_play_builtin(pcm, count, &recording);
                audio_diag_speaker_finish(false);
                audio_diag_apply_deferred_force_off_locked();
                xSemaphoreGive(s_audio_backend_mutex);
            }
            continue;
        }
        if(has_item) {
            board_audio_diag_play(&item);
            continue;
        }
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

esp_err_t board_audio_diag_init_async(void)
{
    bool create = false;
    portENTER_CRITICAL(&s_audio_feedback_mux);
    const bool ready = s_audio_task != NULL && s_audio_backend_mutex != NULL;
    if(s_audio_task == NULL && !s_audio_init_in_progress) {
        sv_audio_feedback_queue_init(&s_audio_feedback_queue);
        s_audio_init_in_progress = true;
        create = true;
    }
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(!create) return ready ? ESP_OK : ESP_ERR_INVALID_STATE;

    SemaphoreHandle_t backend_mutex =
        xSemaphoreCreateMutexStatic(&s_audio_backend_mutex_buffer);
    if(backend_mutex == NULL) {
        portENTER_CRITICAL(&s_audio_feedback_mux);
        s_audio_init_in_progress = false;
        portEXIT_CRITICAL(&s_audio_feedback_mux);
        return ESP_ERR_NO_MEM;
    }
    TaskHandle_t task = xTaskCreateStatic(board_audio_diag_worker,
                                          "sv_audio",
                                          AUDIO_DIAG_ASYNC_TASK_STACK_BYTES,
                                          NULL,
                                          4,
                                          s_audio_task_stack,
                                          &s_audio_task_buffer);
    portENTER_CRITICAL(&s_audio_feedback_mux);
    s_audio_backend_mutex = backend_mutex;
    s_audio_task = task;
    s_audio_init_in_progress = false;
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    return task != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

bool board_audio_diag_play_async(board_audio_diag_code_t code)
{
    const sv_feedback_suppression_t policy = sv_sound_feedback_suppression_read();
    bool queued = false;
    TaskHandle_t task;
    portENTER_CRITICAL(&s_audio_feedback_mux);
    task = s_audio_task;
    if(task != NULL && sv_sound_effects_enabled && !sv_sound_asset_transfer_active() &&
       !policy.usb_audio_streaming && !policy.ota_active) {
        queued = sv_audio_feedback_queue_push(
            &s_audio_feedback_queue,
            (sv_audio_feedback_item_t) {
                .identity = (uint8_t)code,
                .priority = audio_feedback_priority(code),
                .kind = SV_AUDIO_FEEDBACK_ITEM_DIAGNOSTIC,
            });
    }
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(queued) xTaskNotifyGive(task);
    return queued;
}

sv_sound_feedback_result_t sv_sound_feedback_request(sv_feedback_cue_t cue)
{
    if(cue < SV_FEEDBACK_NAVIGATE || cue > SV_FEEDBACK_VOICE_STOP) return SV_SOUND_FEEDBACK_INVALID;
    const sv_feedback_suppression_t policy = sv_sound_feedback_suppression_read();
    sv_sound_feedback_result_t result = SV_SOUND_FEEDBACK_UNAVAILABLE;
    portENTER_CRITICAL(&s_audio_feedback_mux);
    TaskHandle_t task = s_audio_task;
    if(task) {
        if(!sv_sound_effects_enabled || sv_sound_asset_transfer_active() ||
           sv_feedback_suppression_is_active(&policy)) {
            result = SV_SOUND_FEEDBACK_SUPPRESSED;
        } else {
            bool queued = sv_audio_feedback_queue_push(&s_audio_feedback_queue,
                (sv_audio_feedback_item_t){.identity = (uint8_t)cue,
                    .priority = sv_feedback_cue_priority(cue), .kind = SV_AUDIO_FEEDBACK_ITEM_SEMANTIC});
            result = queued ? SV_SOUND_FEEDBACK_QUEUED : SV_SOUND_FEEDBACK_BUSY;
        }
    }
    portEXIT_CRITICAL(&s_audio_feedback_mux);
    if(result == SV_SOUND_FEEDBACK_QUEUED) xTaskNotifyGive(task);
    return result;
}
