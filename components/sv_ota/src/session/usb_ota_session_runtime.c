#include "usb_ota_session_runtime.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_err.h"
#if CONFIG_DEBUG_LOG_ENABLE
#include "esp_log.h"
#endif
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "mbedtls/sha256.h"
#include "slashvibe_ota_attempt_record.h"
#include "session_platform.h"
#ifdef SLASHVIBE_UI_ASSET_OTA
#include "usb_ui_assets_ota.h"
#endif

#define USB_OTA_SESSION_IDLE_TIMEOUT_MS 15000
#define USB_OTA_SESSION_FLASH_BATCH_SIZE 4096
#define USB_OTA_SESSION_EVENT_TIMEOUT_MS 15000

typedef struct {
    bool active;
    bool finished;
    bool sha_ready;
    bool resource_phase;
    size_t expected_size;
    size_t written;
    uint8_t expected_sha[32];
    mbedtls_sha256_context sha_ctx;
    const esp_partition_t *partition;
    esp_ota_handle_t ota_handle;
    TickType_t last_activity_tick;
    size_t flash_batch_len;
    uint8_t flash_batch[USB_OTA_SESSION_FLASH_BATCH_SIZE];
} usb_ota_session_t;

typedef struct {
    usb_ota_session_runtime_status_t status;
    usb_ota_event_type_t phase;
    bool flash_started;
    bool verification_started;
    bool valid;
} usb_ota_public_snapshot_t;

static usb_ota_session_t s_ota;
static portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;
static usb_ota_public_snapshot_t s_public_snapshot = {
    .status.partition = "-",
};
static StaticSemaphore_t s_event_mutex_storage;
static SemaphoreHandle_t s_event_mutex;
static usb_ota_event_cb_t s_event_cb;
static void *s_event_user;
static sv_ota_session_platform_t s_platform;

esp_err_t usb_ota_session_runtime_init(const sv_ota_session_platform_t *platform)
{
    if(platform == NULL || platform->write_line == NULL || platform->write_formatted == NULL ||
       platform->external_update_active == NULL) return ESP_ERR_INVALID_ARG;
    if(s_event_mutex != NULL) {
        return platform->write_line == s_platform.write_line &&
               platform->write_formatted == s_platform.write_formatted &&
               platform->external_update_active == s_platform.external_update_active ?
               ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_event_mutex = xSemaphoreCreateMutexStatic(&s_event_mutex_storage);
    if(s_event_mutex == NULL) return ESP_ERR_NO_MEM;
    s_platform = *platform;
    return ESP_OK;
}

bool sv_ota_session_platform_ready(void)
{
    return s_event_mutex != NULL;
}

const sv_ota_session_platform_t *sv_ota_session_platform(void)
{
    configASSERT(sv_ota_session_platform_ready());
    return &s_platform;
}

static SemaphoreHandle_t ota_lock_events(void)
{
    configASSERT(s_event_mutex != NULL);
    BaseType_t taken = xSemaphoreTake(s_event_mutex, pdMS_TO_TICKS(USB_OTA_SESSION_EVENT_TIMEOUT_MS));
    configASSERT(taken == pdTRUE);
    (void)taken;
    return s_event_mutex;
}

static usb_ota_event_t ota_event_from_status(
    usb_ota_event_type_t type,
    const usb_ota_session_runtime_status_t *status,
    bool replay)
{
    return (usb_ota_event_t) {
        .type = type,
        .expected_size = status->expected_size,
        .written = status->written,
        .partition = status->partition,
        .replay = replay,
    };
}

static bool ota_replay_snapshot(const usb_ota_public_snapshot_t *snapshot,
                                usb_ota_event_cb_t callback,
                                void *callback_user)
{
    if(snapshot == NULL || !snapshot->valid || callback == NULL) return true;

    if(snapshot->phase == USB_OTA_EVENT_ABORT &&
       snapshot->status.expected_size == 0U) {
        usb_ota_event_t event = ota_event_from_status(
            USB_OTA_EVENT_ABORT, &snapshot->status, true);
        return callback(&event, callback_user);
    }

    usb_ota_event_t event = ota_event_from_status(
        USB_OTA_EVENT_BEGIN, &snapshot->status, true);
    if(!callback(&event, callback_user)) return false;
    if(snapshot->flash_started) {
        event.type = USB_OTA_EVENT_FLASH_BEGIN;
        if(!callback(&event, callback_user)) return false;
    }
    if(snapshot->phase == USB_OTA_EVENT_PROGRESS ||
       snapshot->phase == USB_OTA_EVENT_VERIFYING ||
       snapshot->phase == USB_OTA_EVENT_DONE ||
       (snapshot->phase == USB_OTA_EVENT_ABORT &&
        snapshot->status.written > 0U)) {
        event.type = USB_OTA_EVENT_PROGRESS;
        if(!callback(&event, callback_user)) return false;
    }
    if(snapshot->verification_started) {
        event.type = USB_OTA_EVENT_VERIFYING;
        if(!callback(&event, callback_user)) return false;
    }
    if(snapshot->phase == USB_OTA_EVENT_DONE ||
       snapshot->phase == USB_OTA_EVENT_ABORT) {
        event.type = snapshot->phase;
        if(!callback(&event, callback_user)) return false;
    }
    return true;
}

static void ota_abort_rejected_observer_locked(
    usb_ota_event_cb_t callback,
    void *callback_user,
    const usb_ota_session_runtime_status_t *status,
    bool publish_abort_snapshot,
    bool unregister_observer)
{
    if(callback == NULL || status == NULL) return;

    if(publish_abort_snapshot) {
        taskENTER_CRITICAL(&s_status_lock);
        s_public_snapshot.status = *status;
        s_public_snapshot.phase = USB_OTA_EVENT_ABORT;
        s_public_snapshot.valid = true;
        taskEXIT_CRITICAL(&s_status_lock);
    }

    usb_ota_event_t abort_event = ota_event_from_status(
        USB_OTA_EVENT_ABORT, status, false);
    (void)callback(&abort_event, callback_user);

    if(unregister_observer) {
        taskENTER_CRITICAL(&s_status_lock);
        if(s_event_cb == callback && s_event_user == callback_user) {
            s_event_cb = NULL;
            s_event_user = NULL;
        }
        taskEXIT_CRITICAL(&s_status_lock);
    }
}

static bool ota_publish_status(usb_ota_event_type_t type,
                               bool abort_rejected_observer)
{
    SemaphoreHandle_t event_mutex = ota_lock_events();

    usb_ota_event_cb_t callback;
    void *callback_user;
    usb_ota_session_runtime_status_t status = {
        .active = s_ota.active,
        .finished = s_ota.finished,
        .expected_size = s_ota.expected_size,
        .written = s_ota.written,
        .partition = s_ota.partition ? s_ota.partition->label : "-",
    };

    taskENTER_CRITICAL(&s_status_lock);
    s_public_snapshot.status = status;
    s_public_snapshot.phase = type;
    if(type == USB_OTA_EVENT_BEGIN) {
        s_public_snapshot.flash_started = false;
    } else if(type == USB_OTA_EVENT_FLASH_BEGIN ||
              type == USB_OTA_EVENT_PROGRESS ||
              type == USB_OTA_EVENT_VERIFYING ||
              type == USB_OTA_EVENT_DONE) {
        s_public_snapshot.flash_started = true;
    }
    if(type == USB_OTA_EVENT_VERIFYING || type == USB_OTA_EVENT_DONE) {
        s_public_snapshot.verification_started = true;
    }
    s_public_snapshot.valid = true;
    callback = s_event_cb;
    callback_user = s_event_user;
    taskEXIT_CRITICAL(&s_status_lock);

    bool accepted = true;
    if(callback != NULL) {
        usb_ota_event_t event = ota_event_from_status(type, &status, false);
        accepted = callback(&event, callback_user);
        if(!accepted && abort_rejected_observer) {
            ota_abort_rejected_observer_locked(callback,
                                               callback_user,
                                               &status,
                                               true,
                                               false);
        }
    }
    xSemaphoreGive(event_mutex);
    return accepted;
}

static void ota_clear_public_status(void)
{
    SemaphoreHandle_t event_mutex = ota_lock_events();
    taskENTER_CRITICAL(&s_status_lock);
    s_public_snapshot = (usb_ota_public_snapshot_t) {
        .status.partition = "-",
    };
    taskEXIT_CRITICAL(&s_status_lock);
    xSemaphoreGive(event_mutex);
}

static bool ota_flush_flash_batch(void)
{
    if(s_ota.flash_batch_len == 0) {
        return true;
    }

    esp_err_t ret = esp_ota_write(s_ota.ota_handle,
                                  s_ota.flash_batch,
                                  s_ota.flash_batch_len);
    if(ret != ESP_OK) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR ota_write %s", esp_err_to_name(ret));
        return false;
    }

    s_ota.flash_batch_len = 0;
    return true;
}

static bool ota_buffer_flash_data(const uint8_t *data, size_t len)
{
    size_t offset = 0;
    while(offset < len) {
        size_t available = sizeof(s_ota.flash_batch) - s_ota.flash_batch_len;
        size_t copy_len = len - offset;
        if(copy_len > available) {
            copy_len = available;
        }

        memcpy(s_ota.flash_batch + s_ota.flash_batch_len,
               data + offset,
               copy_len);
        s_ota.flash_batch_len += copy_len;
        offset += copy_len;

        if(s_ota.flash_batch_len == sizeof(s_ota.flash_batch) &&
           !ota_flush_flash_batch()) {
            return false;
        }
    }
    return true;
}

void usb_ota_session_runtime_set_event_callback(usb_ota_event_cb_t cb, void *user)
{
    SemaphoreHandle_t event_mutex = ota_lock_events();

    usb_ota_public_snapshot_t snapshot;
    taskENTER_CRITICAL(&s_status_lock);
    s_event_cb = cb;
    s_event_user = user;
    snapshot = s_public_snapshot;
    taskEXIT_CRITICAL(&s_status_lock);

    const bool accepted = ota_replay_snapshot(&snapshot, cb, user);
    if(!accepted) {
        ota_abort_rejected_observer_locked(cb,
                                           user,
                                           &snapshot.status,
                                           false,
                                           true);
    }
    xSemaphoreGive(event_mutex);
}

bool usb_ota_session_runtime_is_active(void)
{
    bool active;
    taskENTER_CRITICAL(&s_status_lock);
    active = s_public_snapshot.status.active;
    taskEXIT_CRITICAL(&s_status_lock);
    return active;
}

void usb_ota_session_runtime_get_status(usb_ota_session_runtime_status_t *status)
{
    if (!status) {
        return;
    }

    taskENTER_CRITICAL(&s_status_lock);
    *status = s_public_snapshot.status;
    taskEXIT_CRITICAL(&s_status_lock);
}

static void ota_reset_application_state(void)
{
    if (s_ota.active && s_ota.ota_handle != 0) {
        esp_ota_abort(s_ota.ota_handle);
    }
    if (s_ota.sha_ready) {
        mbedtls_sha256_free(&s_ota.sha_ctx);
    }
    memset(&s_ota, 0, sizeof(s_ota));
    ota_clear_public_status();
}

void usb_ota_session_runtime_reset(void)
{
#ifdef SLASHVIBE_UI_ASSET_OTA
    esp_err_t abort_result = usb_ui_assets_ota_abort();
    if(abort_result != ESP_OK) {
#if CONFIG_DEBUG_LOG_ENABLE
        ESP_LOGW("ota", "SVDBG:OTA retained transaction error=%s", esp_err_to_name(abort_result));
#endif
    }
#endif
    ota_reset_application_state();
}

#ifdef SLASHVIBE_UI_ASSET_OTA
bool usb_ota_session_runtime_prepare_assets(size_t size, const esp_partition_t *app)
{
    if(s_ota.active || app == NULL || size == 0U) return false;
    ota_reset_application_state();
    s_ota.active = true;
    s_ota.resource_phase = true;
    s_ota.partition = app;
    s_ota.expected_size = size;
    s_ota.last_activity_tick = xTaskGetTickCount();
    if(!ota_publish_status(USB_OTA_EVENT_BEGIN, true)) {
        ota_reset_application_state();
        return false;
    }
    (void)ota_publish_status(USB_OTA_EVENT_FLASH_BEGIN, false);
    return true;
}

bool usb_ota_session_runtime_assets_progress(size_t written, bool verifying)
{
    if(!s_ota.active || !s_ota.resource_phase || written > s_ota.expected_size) return false;
    s_ota.written = written;
    s_ota.last_activity_tick = xTaskGetTickCount();
    return ota_publish_status(verifying ? USB_OTA_EVENT_VERIFYING : USB_OTA_EVENT_PROGRESS,
                              verifying);
}
#endif

void usb_ota_session_runtime_abort_with_event(void)
{
    (void)ota_publish_status(USB_OTA_EVENT_ABORT, false);
    usb_ota_session_runtime_reset();
}

bool usb_ota_session_runtime_abort_if_timed_out(void)
{
    if (!s_ota.active) {
        return false;
    }

    TickType_t idle_ticks = xTaskGetTickCount() - s_ota.last_activity_tick;
    if (idle_ticks < pdMS_TO_TICKS(USB_OTA_SESSION_IDLE_TIMEOUT_MS)) {
        return false;
    }

    sv_ota_session_platform()->write_formatted("SVOTA:ERR idle timeout written=%u expected=%u timeout_ms=%u",
                           (unsigned)s_ota.written,
                           (unsigned)s_ota.expected_size,
                           (unsigned)USB_OTA_SESSION_IDLE_TIMEOUT_MS);
    usb_ota_session_runtime_abort_with_event();
    return true;
}

bool usb_ota_session_runtime_begin(size_t expected_size,
                                   const uint8_t *expected_sha,
                                   size_t expected_sha_len)
{
    if(!sv_ota_session_platform_ready()) return false;
    if (sv_ota_session_platform()->external_update_active()) {
        sv_ota_session_platform()->write_line("SVOTA:ERR RX UART OTA active");
        return false;
    }
    /* The runtime owns the final integrity gate; digest verification cannot be
     * disabled by an adapter or a malformed transport request. */
    if(expected_sha == NULL || expected_sha_len != sizeof(s_ota.expected_sha)) {
        sv_ota_session_platform()->write_line("SVOTA:ERR sha is required");
        return false;
    }
#ifdef SLASHVIBE_UI_ASSET_OTA
    if(!usb_ui_assets_ota_matches_app_begin(expected_size, expected_sha, expected_sha_len) ||
       (usb_ui_assets_ota_has_bundle() && s_ota.active && !s_ota.resource_phase)) {
        sv_ota_session_platform()->write_line("SVOTA:ERR bundle not ready or App identity mismatch");
        return false;
    }
    /* Resources that have already been verified for the same transaction can enter the App phase, but their paired evidence cannot be reset/aborted. */
    ota_reset_application_state();
#else
    usb_ota_session_runtime_reset();
#endif

    s_ota.expected_size = expected_size;
    s_ota.partition = esp_ota_get_next_update_partition(NULL);
    s_ota.written = 0;
    s_ota.active = true;
    if(!ota_publish_status(USB_OTA_EVENT_BEGIN, true)) {
        sv_ota_session_platform()->write_line("SVOTA:ERR display prepare timeout");
        usb_ota_session_runtime_reset();
        return false;
    }
    if (!s_ota.partition) {
        sv_ota_session_platform()->write_line("SVOTA:ERR no update partition");
        usb_ota_session_runtime_abort_with_event();
        return false;
    }
    if (expected_size == 0 || expected_size > s_ota.partition->size) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR size %u invalid for partition %u",
                                   (unsigned)expected_size, (unsigned)s_ota.partition->size);
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    (void)ota_publish_status(USB_OTA_EVENT_FLASH_BEGIN, false);

    esp_err_t ret = esp_ota_begin(s_ota.partition, expected_size, &s_ota.ota_handle);
    if (ret != ESP_OK) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR ota_begin %s", esp_err_to_name(ret));
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    mbedtls_sha256_init(&s_ota.sha_ctx);
    mbedtls_sha256_starts(&s_ota.sha_ctx, 0);

    s_ota.last_activity_tick = xTaskGetTickCount();
    memcpy(s_ota.expected_sha, expected_sha, sizeof(s_ota.expected_sha));
    s_ota.sha_ready = true;
    sv_ota_session_platform()->write_formatted("SVOTA:BEGIN partition=%s size=%u",
                               s_ota.partition->label,
                               (unsigned)expected_size);
    return true;
}

bool usb_ota_session_runtime_write_chunk(size_t offset,
                                         const uint8_t *data,
                                         size_t len)
{
    if (!s_ota.active || !s_ota.sha_ready || !data || len == 0) {
        sv_ota_session_platform()->write_line("SVOTA:ERR no active session");
        return false;
    }
    if (offset != s_ota.written) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR offset mismatch expected=%u got=%u",
                                   (unsigned)s_ota.written, (unsigned)offset);
        usb_ota_session_runtime_abort_with_event();
        return false;
    }
    if (s_ota.written + len > s_ota.expected_size) {
        sv_ota_session_platform()->write_line("SVOTA:ERR overflow");
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    s_ota.last_activity_tick = xTaskGetTickCount();
    if(!ota_buffer_flash_data(data, len)) {
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    mbedtls_sha256_update(&s_ota.sha_ctx, data, len);
    s_ota.written += len;
    s_ota.last_activity_tick = xTaskGetTickCount();
    (void)ota_publish_status(USB_OTA_EVENT_PROGRESS, false);
    return true;
}

bool usb_ota_session_runtime_finish(void)
{
    if (!s_ota.active || s_ota.resource_phase) {
        sv_ota_session_platform()->write_line("SVOTA:ERR no active session");
        return false;
    }
    if (s_ota.written != s_ota.expected_size) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR size mismatch written=%u expected=%u",
                                   (unsigned)s_ota.written,
                                   (unsigned)s_ota.expected_size);
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    if(!ota_flush_flash_batch()) {
        usb_ota_session_runtime_abort_with_event();
        return false;
    }
    if(!ota_publish_status(USB_OTA_EVENT_VERIFYING, true)) {
        sv_ota_session_platform()->write_line("SVOTA:ERR verification display timeout");
        usb_ota_session_runtime_reset();
        return false;
    }

    uint8_t sha[32];
    mbedtls_sha256_finish(&s_ota.sha_ctx, sha);
    mbedtls_sha256_free(&s_ota.sha_ctx);
    s_ota.sha_ready = false;

    if (memcmp(sha, s_ota.expected_sha, sizeof(sha)) != 0) {
        sv_ota_session_platform()->write_line("SVOTA:ERR sha mismatch");
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    esp_err_t ret = esp_ota_end(s_ota.ota_handle);
    if (ret != ESP_OK) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR ota_end %s", esp_err_to_name(ret));
        s_ota.ota_handle = 0;
        usb_ota_session_runtime_abort_with_event();
        return false;
    }
    s_ota.ota_handle = 0;

#ifdef SLASHVIBE_UI_ASSET_OTA
    if(usb_ui_assets_ota_has_bundle()) {
        /* Like resources, the app binds metadata to actual flash content, rather than relying solely on the stream summary. */
        mbedtls_sha256_context readback;
        mbedtls_sha256_init(&readback);
        int hash_result = mbedtls_sha256_starts(&readback, 0);
        for(size_t offset = 0; hash_result == 0 && offset < s_ota.expected_size;) {
            size_t count = s_ota.expected_size - offset;
            if(count > sizeof(s_ota.flash_batch)) count = sizeof(s_ota.flash_batch);
            ret = esp_partition_read(s_ota.partition, offset, s_ota.flash_batch, count);
            if(ret != ESP_OK) { hash_result = -1; break; }
            hash_result = mbedtls_sha256_update(&readback, s_ota.flash_batch, count);
            offset += count;
        }
        if(hash_result == 0) hash_result = mbedtls_sha256_finish(&readback, sha);
        mbedtls_sha256_free(&readback);
        esp_app_desc_t description;
        if(hash_result != 0 || memcmp(sha, s_ota.expected_sha, 32) != 0 ||
           esp_ota_get_partition_description(s_ota.partition, &description) != ESP_OK ||
           strcmp(description.project_name, "lvgl_demo_v9") != 0) {
            sv_ota_session_platform()->write_line("SVOTA:ERR bundle App readback/identity failed");
            usb_ota_session_runtime_abort_with_event();
            return false;
        }
        ret = usb_ui_assets_ota_prepare_activation(s_ota.partition, s_ota.expected_size,
                                                   sha, description.app_elf_sha256);
        if(ret != ESP_OK) {
            sv_ota_session_platform()->write_formatted("SVOTA:ERR bundle metadata %s", esp_err_to_name(ret));
            usb_ota_session_runtime_abort_with_event();
            return false;
        }
    }
#endif

    uint32_t attempt_sequence = 0;
    ret = sv_ota_attempt_record_arm(s_ota.partition, &attempt_sequence);
    if(ret != ESP_OK) {
        sv_ota_session_platform()->write_formatted("SVOTA:ERR recovery_record %s", esp_err_to_name(ret));
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    ret = esp_ota_set_boot_partition(s_ota.partition);
    if (ret != ESP_OK) {
        const esp_err_t cancel_result =
            sv_ota_attempt_record_acknowledge(attempt_sequence);
        if(cancel_result != ESP_OK) {
            sv_ota_session_platform()->write_formatted("SVOTA:ERR recovery_record_cancel %s",
                                   esp_err_to_name(cancel_result));
        }
        sv_ota_session_platform()->write_formatted("SVOTA:ERR set_boot %s", esp_err_to_name(ret));
        usb_ota_session_runtime_abort_with_event();
        return false;
    }

    s_ota.active = false;
    s_ota.finished = true;
#ifdef SLASHVIBE_UI_ASSET_OTA
    usb_ui_assets_ota_activation_committed();
#endif
    (void)ota_publish_status(USB_OTA_EVENT_DONE, false);
    sv_ota_session_platform()->write_formatted("SVOTA:DONE partition=%s bytes=%u",
                               s_ota.partition->label,
                               (unsigned)s_ota.written);
    return true;
}

void usb_ota_session_runtime_report_boot_state(void)
{
#if CONFIG_DEBUG_LOG_ENABLE
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *configured = esp_ota_get_boot_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);

    ESP_LOGI("ota", "SVDBG:OTA BOOT running=%s@0x%lx configured=%s@0x%lx next=%s@0x%lx",
                               running ? running->label : "-",
                               running ? (unsigned long)running->address : 0UL,
                               configured ? configured->label : "-",
                               configured ? (unsigned long)configured->address : 0UL,
                               next ? next->label : "-",
                               next ? (unsigned long)next->address : 0UL);
#endif
}
