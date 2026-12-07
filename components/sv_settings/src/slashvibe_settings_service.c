#include "slashvibe_settings_service.h"

#include <string.h>
#include "persistence.h"
#include "storage.h"

#if !defined(SLASHVIBE_HOST_TEST)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#endif

typedef struct {
    bool valid;
    sv_settings_sync_message_t request;
    sv_settings_sync_message_t response;
} settings_request_cache_t;

enum { SETTINGS_REQUEST_CACHE_COUNT = 8U };

static sv_settings_t s_snapshot;
static settings_request_cache_t s_request_cache[SETTINGS_REQUEST_CACHE_COUNT];
static size_t s_request_cache_next;
static sv_settings_platform_t s_platform;
static bool s_initialized;
static bool s_persistence_ready;
static bool s_degraded;
static bool s_persistence_pending;
static bool s_pending_speaker_volume;
static uint32_t s_stored_revision;
static uint32_t s_failed_revision;
static uint32_t s_load_errors;
static uint32_t s_save_errors;
static sv_settings_t s_pending_snapshot;
#if defined(SLASHVIBE_HOST_TEST)
static bool s_test_fail_try_lock;
#endif
#if !defined(SLASHVIBE_HOST_TEST)
static SemaphoreHandle_t s_mutex;
#endif

static bool lock_service(void)
{
#if defined(SLASHVIBE_HOST_TEST)
    return true;
#else
    return s_mutex != NULL && xSemaphoreTake(s_mutex, portMAX_DELAY) == pdTRUE;
#endif
}

static bool lock_service_with_timeout(uint32_t timeout_ms)
{
#if defined(SLASHVIBE_HOST_TEST)
    (void)timeout_ms;
    return !s_test_fail_try_lock;
#else
    return s_mutex != NULL &&
           xSemaphoreTake(s_mutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
#endif
}

static void unlock_service(void)
{
#if !defined(SLASHVIBE_HOST_TEST)
    (void)xSemaphoreGive(s_mutex);
#endif
}

static void clear_request_cache(void)
{
    memset(s_request_cache, 0, sizeof(s_request_cache));
    s_request_cache_next = 0U;
}

static bool replay_cached_request_locked(
    const sv_settings_sync_message_t *command,
    sv_settings_sync_message_t *response)
{
    for(size_t i = 0; i < SETTINGS_REQUEST_CACHE_COUNT; ++i) {
        const settings_request_cache_t *cached = &s_request_cache[i];
        if(!cached->valid || command->request_id != cached->request.request_id) continue;
        *response = cached->response;
        if(!sv_settings_sync_request_equal(command, &cached->request)) {
            response->status = SV_SETTINGS_SYNC_REQUEST_ID_REUSED;
            response->authoritative_revision = s_snapshot.revision;
            response->snapshot = s_snapshot;
        }
        return true;
    }
    return false;
}

static void cache_response_locked(const sv_settings_sync_message_t *command,
                                   const sv_settings_sync_message_t *response)
{
    if(s_degraded || response->status == SV_SETTINGS_SYNC_BUSY) return;
    s_request_cache[s_request_cache_next] = (settings_request_cache_t) {
        .valid = true,
        .request = *command,
        .response = *response,
    };
    s_request_cache_next = (s_request_cache_next + 1U) % SETTINGS_REQUEST_CACHE_COUNT;
}

static void canonicalize_joystick_fields(sv_settings_t *snapshot)
{
    sv_joystick_mapping_t mapping = {
        .transform = (sv_joystick_transform_t)snapshot->joystick_transform,
    };
    sv_joystick_mapping_canonicalize(&mapping);
    snapshot->joystick_transform = (uint8_t)mapping.transform;
}

static void apply_fields(sv_settings_t *candidate,
                         const sv_settings_t *values,
                         uint32_t field_mask)
{
    if((field_mask & SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM) != 0U)
        candidate->joystick_transform = values->joystick_transform;
    if((field_mask & SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM) != 0U)
        canonicalize_joystick_fields(candidate);
    if((field_mask & SV_SETTINGS_FIELD_BRIGHTNESS) != 0U)
        candidate->brightness_percent = values->brightness_percent;
    if((field_mask & SV_SETTINGS_FIELD_SOUND_EFFECTS) != 0U)
        candidate->sound_effects = values->sound_effects;
    if((field_mask & SV_SETTINGS_FIELD_STARTUP_SOUND) != 0U)
        candidate->startup_sound_enabled = values->startup_sound_enabled;
    if((field_mask & SV_SETTINGS_FIELD_STARTUP_PRESET) != 0U)
        candidate->startup_preset = values->startup_preset;
    if ((field_mask & SV_SETTINGS_FIELD_SPEAKER_VOLUME) != 0U) {
        candidate->speaker_volume_bps = values->speaker_volume_bps;
        candidate->speaker_volume_state = SV_SETTINGS_SPEAKER_VOLUME_SET;
    }
}

static uint32_t changed_fields(const sv_settings_t *lhs,
                               const sv_settings_t *rhs)
{
    uint32_t mask = 0U;
    if(lhs->joystick_transform != rhs->joystick_transform)
        mask |= SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM;
    if(lhs->brightness_percent != rhs->brightness_percent) mask |= SV_SETTINGS_FIELD_BRIGHTNESS;
    if(lhs->sound_effects != rhs->sound_effects) mask |= SV_SETTINGS_FIELD_SOUND_EFFECTS;
    if(lhs->startup_sound_enabled != rhs->startup_sound_enabled) mask |= SV_SETTINGS_FIELD_STARTUP_SOUND;
    if(lhs->startup_preset != rhs->startup_preset) mask |= SV_SETTINGS_FIELD_STARTUP_PRESET;
    if (lhs->speaker_volume_bps != rhs->speaker_volume_bps ||
        lhs->speaker_volume_state != rhs->speaker_volume_state) {
        mask |= SV_SETTINGS_FIELD_SPEAKER_VOLUME;
    }
    return mask;
}

static void enter_degraded(const sv_settings_t *last_persisted)
{
    uint32_t revision = last_persisted->revision;
    s_snapshot = *last_persisted;
    s_platform.readback(&s_snapshot);
    s_snapshot.revision = revision; /* Hardware can report values, never a commit revision. */
    s_persistence_ready = false;
    s_degraded = true;
    s_persistence_pending = false;
    clear_request_cache();
}

static esp_err_t persist_settings(const sv_settings_t *snapshot, bool speaker_volume)
{
    esp_err_t result = speaker_volume ?
        sv_settings_save_speaker_volume(snapshot->speaker_volume_bps, snapshot->revision) :
        sv_settings_save(snapshot);
    if(result == ESP_OK) {
        s_stored_revision = snapshot->revision;
        s_failed_revision = 0;
    } else {
        ++s_save_errors;
        s_failed_revision = snapshot->revision;
    }
    return result;
}

static void capture_view_locked(sv_settings_view_t *out)
{
    out->snapshot = s_snapshot;
    out->runtime_consistent = !s_degraded;
    out->supports_speaker_volume = s_platform.supports_speaker_volume;
    out->load_errors = s_load_errors;
    out->save_errors = s_save_errors;
    if(s_degraded) out->persistence = SV_SETTINGS_STORAGE_UNKNOWN;
    else if(s_failed_revision == s_snapshot.revision) out->persistence = SV_SETTINGS_STORAGE_FAILED;
    else if(s_persistence_pending) out->persistence = SV_SETTINGS_STORAGE_PENDING;
    else if(s_stored_revision == s_snapshot.revision) out->persistence = SV_SETTINGS_STORAGE_STORED;
    else out->persistence = SV_SETTINGS_STORAGE_UNKNOWN;
}

esp_err_t sv_settings_read_view(sv_settings_view_t *out, uint32_t timeout_ms)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    if(!lock_service_with_timeout(timeout_ms)) return ESP_ERR_TIMEOUT;
    bool ready = s_initialized;
    if(ready) capture_view_locked(out);
    unlock_service();
    return ready ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t sv_settings_init(const sv_settings_platform_t *platform)
{
    if(platform == NULL || !platform->apply || !platform->readback) return ESP_ERR_INVALID_ARG;
#if !defined(SLASHVIBE_HOST_TEST)
    if(s_mutex == NULL) s_mutex = xSemaphoreCreateMutex();
    if(s_mutex == NULL) return ESP_ERR_NO_MEM;
#endif
    if(!lock_service()) return ESP_ERR_INVALID_STATE;
    if(s_persistence_pending) {
        unlock_service();
        return ESP_ERR_INVALID_STATE;
    }
    s_platform = *platform;
    s_stored_revision = 0;
    s_failed_revision = 0;
    s_persistence_pending = false;
    s_pending_speaker_volume = false;
    s_initialized = false;
    s_persistence_ready = false;
    s_degraded = false;
    sv_settings_t loaded = sv_settings_defaults();
    esp_err_t load = sv_settings_load(&loaded);
    if(load == ESP_OK) s_stored_revision = loaded.revision;
    else if(load != ESP_ERR_NVS_NOT_FOUND) ++s_load_errors;
    if (platform->supports_speaker_volume) {
        uint32_t volume_revision;
        const esp_err_t volume_load = sv_settings_load_speaker_volume(
            &loaded.speaker_volume_bps, &volume_revision);
        if (volume_load == ESP_OK) {
            loaded.speaker_volume_state = SV_SETTINGS_SPEAKER_VOLUME_SET;
            if (volume_revision > loaded.revision) {
                loaded.revision = volume_revision;
                if (load == ESP_OK) {
                    s_stored_revision = volume_revision;
                }
            }
        } else if (volume_load != ESP_ERR_NVS_NOT_FOUND) {
            loaded.speaker_volume_state = SV_SETTINGS_SPEAKER_VOLUME_UNAVAILABLE;
            ++s_load_errors;
        }
    }
    s_snapshot = loaded;
    clear_request_cache();
    uint32_t runtime_mask = platform->supports_speaker_volume ?
        SV_SETTINGS_FIELD_ALL_MASK : SV_SETTINGS_FIELD_KNOWN_MASK;
    esp_err_t result = s_platform.apply(&loaded, runtime_mask);
    if(result == ESP_OK) {
        s_initialized = true;
        s_persistence_ready = true;
        if(load == ESP_ERR_NVS_NOT_FOUND && persist_settings(&loaded, false) != ESP_OK) {
            if(sv_settings_prepare_persistence()) {
                s_pending_snapshot = loaded;
                s_persistence_pending = true;
                sv_settings_schedule_persistence();
            } else {
                s_initialized = false;
                s_persistence_ready = false;
                result = ESP_ERR_NO_MEM;
            }
        }
    } else {
        const sv_settings_t defaults = sv_settings_defaults();
        (void)s_platform.apply(&defaults, runtime_mask);
    }
    unlock_service();
    return result;
}

bool sv_settings_service_is_ready(void)
{
    if(!lock_service()) return false;
    const bool ready = s_initialized && s_persistence_ready;
    unlock_service();
    return ready;
}

bool sv_settings_service_is_ready_with_timeout(uint32_t timeout_ms,
                                               bool *out_ready)
{
    if(out_ready == NULL || !lock_service_with_timeout(timeout_ms)) return false;
    *out_ready = s_initialized && s_persistence_ready;
    unlock_service();
    return true;
}

bool sv_settings_service_get(sv_settings_t *snapshot)
{
    if(snapshot == NULL || !lock_service()) return false;
    const bool ready = s_initialized;
    if(ready) *snapshot = s_snapshot;
    unlock_service();
    return ready;
}

bool sv_settings_service_get_with_timeout(sv_settings_t *snapshot,
                                          uint32_t timeout_ms)
{
    if(snapshot == NULL || !lock_service_with_timeout(timeout_ms)) return false;
    const bool ready = s_initialized;
    if(ready) *snapshot = s_snapshot;
    unlock_service();
    return ready;
}

static sv_settings_sync_status_t validate_patch(uint32_t field_mask,
                                                const sv_settings_t *values)
{
    if (field_mask != SV_SETTINGS_FIELD_SPEAKER_VOLUME) {
        return sv_settings_snapshot_validate(values, field_mask);
    }
    if (values == NULL) {
        return SV_SETTINGS_SYNC_INVALID_REQUEST;
    }
    return values->speaker_volume_bps <= SV_SETTINGS_SPEAKER_VOLUME_MAX_BPS ?
        SV_SETTINGS_SYNC_OK : SV_SETTINGS_SYNC_INVALID_VALUE;
}

static sv_settings_sync_status_t apply_locked(
    bool defer_save, uint32_t field_mask,
    const sv_settings_t *values,
    sv_settings_t *authoritative)
{
    sv_settings_sync_status_t status = validate_patch(field_mask, values);
    if(status != SV_SETTINGS_SYNC_OK) return status;
    const bool speaker_volume = field_mask == SV_SETTINGS_FIELD_SPEAKER_VOLUME;
    if (speaker_volume && (!s_platform.supports_speaker_volume ||
        s_snapshot.speaker_volume_state == SV_SETTINGS_SPEAKER_VOLUME_UNAVAILABLE)) {
        return SV_SETTINGS_SYNC_PERSIST_FAILED;
    }
    sv_settings_t candidate = s_snapshot;
    apply_fields(&candidate, values, field_mask);
    uint32_t effective_field_mask = field_mask;
    if((field_mask & SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM) != 0U) {
        effective_field_mask |= SV_SETTINGS_FIELD_JOYSTICK_TRANSFORM;
    }
    const uint32_t changes = changed_fields(&s_snapshot, &candidate) & effective_field_mask;
    if(changes == 0U) {
        if(authoritative != NULL) *authoritative = s_snapshot;
        return SV_SETTINGS_SYNC_OK;
    }
    const sv_settings_t previous = s_snapshot;
    candidate.revision = previous.revision + 1U;
    if(candidate.revision == 0U) return SV_SETTINGS_SYNC_APPLY_FAILED;
    if(defer_save && !sv_settings_prepare_persistence()) return SV_SETTINGS_SYNC_PERSIST_FAILED;
    if(s_platform.apply(&candidate, changes) != ESP_OK) {
        if(s_platform.apply(&previous, changes) != ESP_OK) {
            enter_degraded(&previous);
        }
        if(authoritative != NULL) *authoritative = s_snapshot;
        return SV_SETTINGS_SYNC_APPLY_FAILED;
    }
    if(!defer_save && persist_settings(&candidate, speaker_volume) != ESP_OK) {
        if(s_platform.apply(&previous, changes) == ESP_OK) {
            if(authoritative != NULL) *authoritative = s_snapshot;
            return SV_SETTINGS_SYNC_PERSIST_FAILED;
        }
        enter_degraded(&previous);
        if(authoritative != NULL) *authoritative = s_snapshot;
        return SV_SETTINGS_SYNC_APPLY_FAILED;
    }
    s_snapshot = candidate;
    s_persistence_pending = defer_save;
    if(defer_save) {
        s_pending_snapshot = candidate;
        s_pending_speaker_volume = speaker_volume;
        s_failed_revision = 0;
        sv_settings_schedule_persistence();
    } else {
        s_persistence_ready = true;
    }
    if(authoritative != NULL) *authoritative = s_snapshot;
    return SV_SETTINGS_SYNC_OK;
}

sv_settings_sync_status_t sv_settings_service_apply(
    uint32_t field_mask,
    const sv_settings_t *values,
    sv_settings_t *authoritative)
{
    if(!lock_service()) return SV_SETTINGS_SYNC_BUSY;
    /* A synchronous write can only subsume an outstanding write to the same record. */
    const bool different_pending_record = s_persistence_pending &&
        s_pending_speaker_volume != (field_mask == SV_SETTINGS_FIELD_SPEAKER_VOLUME);
    sv_settings_sync_status_t status = s_initialized && !s_degraded && !different_pending_record ?
        apply_locked(false, field_mask, values, authoritative) : SV_SETTINGS_SYNC_BUSY;
    unlock_service();
    return status;
}

/* Called with the service mutex held. A stale revision is a conflict even
 * while the newer revision is waiting for its NVS write. */
static sv_settings_sync_status_t apply_deferred_locked(uint32_t expected_revision,
    uint32_t mask, const sv_settings_t *values)
{
    if(mask == 0) return SV_SETTINGS_SYNC_INVALID_REQUEST;
    sv_settings_sync_status_t status = validate_patch(mask, values);
    if(status != SV_SETTINGS_SYNC_OK) return status;
    if(s_degraded) return SV_SETTINGS_SYNC_BUSY;
    if(expected_revision != s_snapshot.revision) return SV_SETTINGS_SYNC_REVISION_CONFLICT;
    if(s_persistence_pending) return SV_SETTINGS_SYNC_BUSY;
    return apply_locked(true, mask, values, NULL);
}

sv_settings_sync_status_t sv_settings_apply_deferred(uint32_t expected_revision,
    uint32_t mask, const sv_settings_t *values, sv_settings_view_t *out)
{
    if(!out || !values) return SV_SETTINGS_SYNC_INVALID_REQUEST;
    if(!lock_service_with_timeout(0)) return SV_SETTINGS_SYNC_BUSY;
    sv_settings_sync_status_t status = SV_SETTINGS_SYNC_BUSY;
    if(s_initialized) {
        status = apply_deferred_locked(expected_revision, mask, values);
        capture_view_locked(out);
    }
    unlock_service();
    return status;
}

bool sv_settings_service_handle_deferred(
    const sv_settings_sync_message_t *command,
    sv_settings_sync_message_t *response,
    uint32_t timeout_ms)
{
    if(command == NULL || response == NULL || command->request_id == 0U ||
       !lock_service_with_timeout(timeout_ms)) return false;
    if(!s_initialized) {
        unlock_service();
        return false;
    }
    /* A retry replays its result even while that result is awaiting NVS.
     * Only a new request is subject to the pending-write admission gate. */
    if(replay_cached_request_locked(command, response)) {
        unlock_service();
        return true;
    }
    sv_settings_sync_status_t status;
    if(command->kind == SV_SETTINGS_SYNC_COMMAND_APPLY_PATCH) {
        if ((command->field_mask & ~SV_SETTINGS_FIELD_KNOWN_MASK) != 0U) {
            status = SV_SETTINGS_SYNC_UNKNOWN_FIELD;
        } else {
            status = apply_deferred_locked(command->expected_revision, command->field_mask,
                                           &command->snapshot);
        }
    } else if(command->kind == SV_SETTINGS_SYNC_COMMAND_GET_SNAPSHOT) {
        status = s_degraded ? SV_SETTINGS_SYNC_BUSY : SV_SETTINGS_SYNC_OK;
    } else {
        status = SV_SETTINGS_SYNC_UNSUPPORTED_COMMAND;
    }
    *response = (sv_settings_sync_message_t) {
        .kind = command->kind == SV_SETTINGS_SYNC_COMMAND_GET_SNAPSHOT ?
            SV_SETTINGS_SYNC_RESPONSE_SNAPSHOT : SV_SETTINGS_SYNC_RESPONSE_PATCH_RESULT,
        .status = status,
        .request_id = command->request_id,
        .field_mask = SV_SETTINGS_FIELD_KNOWN_MASK,
        .authoritative_revision = s_snapshot.revision,
        .snapshot = s_snapshot,
    };
    cache_response_locked(command, response);
    unlock_service();
    return true;
}

esp_err_t sv_settings_service_retry_persistence(void)
{
    if(!lock_service_with_timeout(0U)) return ESP_ERR_INVALID_STATE;
    if(!s_persistence_pending) {
        unlock_service();
        return ESP_OK;
    }
    esp_err_t result = persist_settings(&s_pending_snapshot, s_pending_speaker_volume);
    if(result == ESP_OK) {
        s_persistence_pending = false;
        s_persistence_ready = true;
    }
    unlock_service();
    return result;
}

bool sv_settings_service_reset_session_with_timeout(uint32_t timeout_ms)
{
    if(!lock_service_with_timeout(timeout_ms)) return false;
    clear_request_cache();
    unlock_service();
    return true;
}

#ifdef SLASHVIBE_HOST_TEST
void sv_settings_service_test_fail_try_lock(bool fail)
{
    s_test_fail_try_lock = fail;
}
#endif

const char *sv_settings_persistence_name(sv_settings_persistence_t state)
{
    switch(state) {
    case SV_SETTINGS_STORAGE_PENDING: return "pending";
    case SV_SETTINGS_STORAGE_STORED: return "stored";
    case SV_SETTINGS_STORAGE_FAILED: return "failed";
    default: return "unknown";
    }
}
