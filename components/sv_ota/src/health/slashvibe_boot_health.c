#include "slashvibe_boot_health.h"

#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "nvs.h"
#include "sdkconfig.h"

#include "slashvibe_boot_health_policy.h"
#include "slashvibe_ota_attempt_record.h"
#include "slashvibe_ui_asset_boot.h"
#include "session_platform.h"
#include "usb_ota_session_runtime.h"

#define SV_BOOT_HEALTH_FAULT_RESTART_MS 5000U
#define SV_BOOT_HEALTH_POLL_MS 250U
#define SV_BOOT_HEALTH_TASK_STACK 4096U
#define SV_BOOT_HEALTH_TASK_PRIORITY 5U
#define SV_BOOT_HEALTH_PARTITION_LABEL_MAX 17U
#define SV_BOOT_HEALTH_NVS_NAMESPACE "sv_boot"
#define SV_BOOT_HEALTH_NVS_INVALID_SHA "invalid_sha"

static const char *TAG = "boot_health";

typedef struct {
    atomic_bool initialized;
    atomic_bool pending_verify;
    atomic_bool monitor_started;
    atomic_bool recovery_detected;
    atomic_bool recovery_notice_pending;
    bool running_attempt_valid;
    uint32_t running_attempt_sequence;
    bool recovery_attempt_valid;
    uint32_t recovery_attempt_sequence;
    bool invalid_fingerprint_valid;
    uint8_t invalid_fingerprint[sizeof(((esp_app_desc_t *)0)->app_elf_sha256)];
    char running_partition[SV_BOOT_HEALTH_PARTITION_LABEL_MAX];
    /* Publish names of immutable states. The query thread will not read strings that were written by the monitoring thread halfway through. */
    _Atomic(const char *) running_state;
    char last_invalid_partition[SV_BOOT_HEALTH_PARTITION_LABEL_MAX];
} sv_boot_health_runtime_t;

static sv_boot_health_runtime_t s_health;
static sv_boot_health_platform_t s_platform;

static const char *ota_state_name(esp_ota_img_states_t state)
{
    switch(state) {
    case ESP_OTA_IMG_NEW:
        return "new";
    case ESP_OTA_IMG_PENDING_VERIFY:
        return "pending_verify";
    case ESP_OTA_IMG_VALID:
        return "valid";
    case ESP_OTA_IMG_INVALID:
        return "invalid";
    case ESP_OTA_IMG_ABORTED:
        return "aborted";
    case ESP_OTA_IMG_UNDEFINED:
    default:
        return "undefined";
    }
}

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if(destination == NULL || capacity == 0) {
        return;
    }
    snprintf(destination, capacity, "%s", source != NULL ? source : "-");
}

static bool invalid_fingerprint_was_acknowledged(const uint8_t *fingerprint, size_t length)
{
    uint8_t stored[sizeof(s_health.invalid_fingerprint)] = {0};
    size_t stored_length = sizeof(stored);
    nvs_handle_t handle;

    if(fingerprint == NULL || length != sizeof(stored)) {
        return false;
    }
    if(nvs_open(SV_BOOT_HEALTH_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }

    const esp_err_t result = nvs_get_blob(handle,
                                          SV_BOOT_HEALTH_NVS_INVALID_SHA,
                                          stored,
                                          &stored_length);
    nvs_close(handle);
    return result == ESP_OK &&
           stored_length == length &&
           memcmp(stored, fingerprint, length) == 0;
}

static esp_err_t acknowledge_invalid_fingerprint(void)
{
    nvs_handle_t handle;
    esp_err_t result = nvs_open(SV_BOOT_HEALTH_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if(result != ESP_OK) {
        return result;
    }

    result = nvs_set_blob(handle,
                          SV_BOOT_HEALTH_NVS_INVALID_SHA,
                          s_health.invalid_fingerprint,
                          sizeof(s_health.invalid_fingerprint));
    if(result == ESP_OK) {
        result = nvs_commit(handle);
    }
    nvs_close(handle);
    return result;
}

static bool attempt_matches_running(const sv_ota_attempt_record_t *attempt,
                                    const esp_partition_t *running)
{
    const esp_app_desc_t *description = esp_app_get_description();
    return running != NULL &&
           description != NULL &&
           sv_ota_attempt_record_matches_identity(
               attempt,
               running->label,
               description->app_elf_sha256,
               sizeof(description->app_elf_sha256));
}

static void acknowledge_running_attempt(void)
{
    if(!s_health.running_attempt_valid) {
        return;
    }

    const esp_err_t result = sv_ota_attempt_record_acknowledge(
        s_health.running_attempt_sequence);
    if(result != ESP_OK) {
        ESP_LOGW(TAG,
                 "Could not confirm OTA attempt %lu: %s",
                 (unsigned long)s_health.running_attempt_sequence,
                 esp_err_to_name(result));
    }
}

static void detect_recovery_notice(const esp_partition_t *running)
{
    sv_ota_attempt_record_t attempt = {0};
    bool attempt_acknowledged = false;
    const esp_err_t attempt_result = sv_ota_attempt_record_load(
        &attempt,
        &attempt_acknowledged);
    const bool attempt_present = attempt_result == ESP_OK;
    const bool attempted_image_running =
        attempt_present && attempt_matches_running(&attempt, running);

    if(attempted_image_running && !attempt_acknowledged) {
        s_health.running_attempt_valid = true;
        s_health.running_attempt_sequence = attempt.sequence;
    } else if(attempt_result != ESP_OK &&
              attempt_result != ESP_ERR_NVS_NOT_FOUND &&
              attempt_result != ESP_ERR_INVALID_VERSION) {
        ESP_LOGW(TAG,
                 "Could not read OTA attempt record: %s",
                 esp_err_to_name(attempt_result));
    }

    const esp_partition_t *last_invalid = esp_ota_get_last_invalid_partition();
    if(last_invalid == NULL) {
        return;
    }

    copy_text(s_health.last_invalid_partition,
              sizeof(s_health.last_invalid_partition),
              last_invalid->label);

    esp_app_desc_t invalid_description;
    const esp_err_t invalid_result = esp_ota_get_partition_description(
        last_invalid,
        &invalid_description);
    const bool invalid_identity_available = invalid_result == ESP_OK;
    if(!invalid_identity_available) {
        ESP_LOGW(TAG,
                 "Could not read invalid image identity from %s: %s",
                 last_invalid->label,
                 esp_err_to_name(invalid_result));
    } else {
        memcpy(s_health.invalid_fingerprint,
               invalid_description.app_elf_sha256,
               sizeof(s_health.invalid_fingerprint));
        s_health.invalid_fingerprint_valid = true;
    }

    bool invalid_matches_attempt = false;
    if(attempt_present) {
        invalid_matches_attempt = invalid_identity_available
                                      ? sv_ota_attempt_record_matches_identity(
                                            &attempt,
                                            last_invalid->label,
                                            invalid_description.app_elf_sha256,
                                            sizeof(invalid_description.app_elf_sha256))
                                      : strcmp(attempt.partition_label,
                                               last_invalid->label) == 0;
    }

    const bool legacy_acknowledged =
        s_health.invalid_fingerprint_valid &&
        invalid_fingerprint_was_acknowledged(
            s_health.invalid_fingerprint,
            sizeof(s_health.invalid_fingerprint));
    const sv_boot_health_recovery_input_t input = {
        .invalid_image_present = true,
        .attempt_record_present = attempt_present,
        .attempted_image_running = attempted_image_running,
        .invalid_image_matches_attempt = invalid_matches_attempt,
        .attempt_acknowledged = attempt_acknowledged,
        .legacy_image_acknowledged = legacy_acknowledged,
    };

    switch(sv_boot_health_recovery_policy_evaluate(&input)) {
    case SV_BOOT_HEALTH_RECOVERY_UPDATE_ATTEMPT:
        s_health.recovery_attempt_valid = true;
        s_health.recovery_attempt_sequence = attempt.sequence;
        s_health.recovery_detected = true;
        s_health.recovery_notice_pending = true;
        break;
    case SV_BOOT_HEALTH_RECOVERY_LEGACY_IMAGE:
        s_health.recovery_detected = true;
        s_health.recovery_notice_pending = true;
        break;
    case SV_BOOT_HEALTH_RECOVERY_NONE:
    default:
        break;
    }
}

esp_err_t sv_boot_health_init(const sv_boot_health_platform_t *platform)
{
    if(platform == NULL || platform->read_readiness == NULL) return ESP_ERR_INVALID_ARG;
#if SLASHVIBE_UI_ASSET_OTA
    if(platform->resources_ready == NULL) return ESP_ERR_INVALID_ARG;
#endif
    if(!sv_ota_session_platform_ready()) return ESP_ERR_INVALID_STATE;
    if(atomic_load(&s_health.initialized)) {
        return platform->context == s_platform.context &&
               platform->read_readiness == s_platform.read_readiness &&
               platform->resources_ready == s_platform.resources_ready ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_platform = *platform;
#if SLASHVIBE_UI_ASSET_OTA
    sv_ui_asset_boot_init(s_platform.resources_ready, s_platform.context);
#endif
    memset(&s_health, 0, sizeof(s_health));
    copy_text(s_health.running_partition, sizeof(s_health.running_partition), "-");
    atomic_store(&s_health.running_state, "unavailable");
    copy_text(s_health.last_invalid_partition,
              sizeof(s_health.last_invalid_partition),
              "-");

    const esp_partition_t *running = esp_ota_get_running_partition();
    if(running != NULL) {
        copy_text(s_health.running_partition,
                  sizeof(s_health.running_partition),
                  running->label);

        esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
        const esp_err_t state_result = esp_ota_get_state_partition(running, &state);
        if(state_result == ESP_OK) {
            atomic_store(&s_health.running_state, ota_state_name(state));
            s_health.pending_verify = state == ESP_OTA_IMG_PENDING_VERIFY;
        } else if(running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
            atomic_store(&s_health.running_state, "factory");
        } else {
            ESP_LOGW(TAG,
                     "Could not read OTA state for %s: %s",
                     running->label,
                     esp_err_to_name(state_result));
        }
    }

    detect_recovery_notice(running);
    if(!s_health.pending_verify && s_health.running_attempt_valid) {
        acknowledge_running_attempt();
    }
    s_health.initialized = true;

#if CONFIG_DEBUG_LOG_ENABLE
    ESP_LOGI(TAG, "SVDBG:OTA HEALTH boot partition=%s state=%s pending_verify=%d last_invalid=%s recovered=%d",
        s_health.running_partition,
        s_health.running_state,
        s_health.pending_verify ? 1 : 0,
        s_health.last_invalid_partition,
        s_health.recovery_detected ? 1 : 0);
#endif
    return ESP_OK;
}

static uint32_t elapsed_ms_since(TickType_t start)
{
    return (uint32_t)((xTaskGetTickCount() - start) * portTICK_PERIOD_MS);
}

static void rollback_and_reboot(const char *reason)
{
#if CONFIG_DEBUG_LOG_ENABLE
    ESP_LOGI(TAG, "SVDBG:OTA HEALTH rollback reason=%s", reason);
#endif
    ESP_LOGE(TAG, "Rejecting pending OTA image: %s", reason);
    vTaskDelay(pdMS_TO_TICKS(100));

    const esp_err_t result = esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP_LOGE(TAG, "Explicit rollback failed: %s; restarting pending image",
             esp_err_to_name(result));
#if CONFIG_DEBUG_LOG_ENABLE
    ESP_LOGI(TAG, "SVDBG:OTA HEALTH rollback_api_error=%s restart=1",
                           esp_err_to_name(result));
#endif
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}

static void boot_health_task(void *argument)
{
    (void)argument;
    const TickType_t started = xTaskGetTickCount();

    while(s_health.pending_verify) {
        const uint32_t elapsed_ms = elapsed_ms_since(started);
        sv_boot_health_readiness_t readiness = {0};
        s_platform.read_readiness(&readiness, s_platform.context);
        sv_boot_health_policy_input_t input = {
            .pending_verify = true,
#ifdef CONFIG_SLASHVIBE_OTA_ROLLBACK_TEST_RESTART_PENDING
            .fault_injection_enabled = true,
#else
            .fault_injection_enabled = false,
#endif
            .fault_restart_window_elapsed = elapsed_ms >= SV_BOOT_HEALTH_FAULT_RESTART_MS,
            .confirmation_deadline_elapsed = elapsed_ms >= SV_BOOT_HEALTH_DEADLINE_MS,
            .main_display_started = readiness.main_display_started,
            .ui_runtime_started = readiness.ui_runtime_started,
            .tinyusb_installed = readiness.tinyusb_installed,
            .ota_active = usb_ota_session_runtime_is_active(),
#if SLASHVIBE_UI_ASSET_OTA
            .resource_verification_blocked = !sv_ui_asset_boot_confirmation_allowed(),
#endif
        };
        const char *waiting_state = "pending_verify";
        if(!input.main_display_started) {
            waiting_state = "wait_display";
        } else if(!input.ui_runtime_started) {
            waiting_state = "wait_ui";
        } else if(!input.tinyusb_installed) {
            waiting_state = "wait_usb";
        } else if(input.ota_active) {
            waiting_state = "wait_ota";
        } else if(input.resource_verification_blocked) {
            waiting_state = "wait_ui_assets";
        }
        atomic_store(&s_health.running_state, waiting_state);

        switch(sv_boot_health_policy_evaluate(&input)) {
        case SV_BOOT_HEALTH_ACTION_CONFIRM: {
            const esp_err_t result = esp_ota_mark_app_valid_cancel_rollback();
            if(result != ESP_OK) {
                rollback_and_reboot("mark_valid_failed");
            }
            s_health.pending_verify = false;
            atomic_store(&s_health.running_state, "valid");
            acknowledge_running_attempt();
#if CONFIG_DEBUG_LOG_ENABLE
            ESP_LOGI(TAG, "SVDBG:OTA HEALTH confirmed partition=%s elapsed_ms=%lu",
                s_health.running_partition,
                (unsigned long)elapsed_ms);
#endif
            ESP_LOGI(TAG, "Confirmed OTA image %s after %lu ms",
                     s_health.running_partition,
                     (unsigned long)elapsed_ms);
            break;
        }
        case SV_BOOT_HEALTH_ACTION_ROLLBACK:
            rollback_and_reboot("health_deadline");
            break;
#ifdef CONFIG_SLASHVIBE_OTA_ROLLBACK_TEST_RESTART_PENDING
        case SV_BOOT_HEALTH_ACTION_RESTART_FOR_TEST:
#if CONFIG_DEBUG_LOG_ENABLE
            ESP_LOGI(TAG, "SVDBG:OTA HEALTH fault_injection=restart_pending partition=%s elapsed_ms=%lu",
                s_health.running_partition,
                (unsigned long)elapsed_ms);
#endif
            ESP_LOGW(TAG, "Fault injection: restarting unconfirmed OTA image");
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
            break;
#endif
        case SV_BOOT_HEALTH_ACTION_WAIT:
        case SV_BOOT_HEALTH_ACTION_NONE:
        default:
            break;
        }

        if(s_health.pending_verify) {
            vTaskDelay(pdMS_TO_TICKS(SV_BOOT_HEALTH_POLL_MS));
        }
    }

    s_health.monitor_started = false;
    vTaskDelete(NULL);
}

esp_err_t sv_boot_health_start_monitor(void)
{
    if(!s_health.initialized) return ESP_ERR_INVALID_STATE;
    if(!s_health.pending_verify) return ESP_OK;
    bool expected = false;
    if(!atomic_compare_exchange_strong(&s_health.monitor_started, &expected, true)) return ESP_OK;
    if(!s_health.pending_verify) {
        atomic_store(&s_health.monitor_started, false);
        return ESP_OK;
    }

    /* Please note that the task may run and complete before the xTaskCreate returns. This is a placeholder, and the task may not complete before the xTaskCreate returns. */
    const BaseType_t result = xTaskCreate(boot_health_task,
                                          "sv_boot_health",
                                          SV_BOOT_HEALTH_TASK_STACK,
                                          NULL,
                                          SV_BOOT_HEALTH_TASK_PRIORITY,
                                          NULL);
    if(result != pdPASS) {
        atomic_store(&s_health.monitor_started, false);
        ESP_LOGE(TAG, "Could not start OTA health monitor");
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void sv_boot_health_get_status(sv_boot_health_status_t *status)
{
    if(status == NULL) {
        return;
    }

    *status = (sv_boot_health_status_t) {
        .running_partition = s_health.running_partition,
        .running_state = s_health.running_state,
        .last_invalid_partition = s_health.last_invalid_partition,
        .initialized = s_health.initialized,
        .pending_verify = s_health.pending_verify,
        .monitor_started = s_health.monitor_started,
        .recovery_detected = s_health.recovery_detected,
        .recovery_notice_pending = s_health.recovery_notice_pending,
    };
}

bool sv_boot_health_recovery_notice_pending(void)
{
    return s_health.recovery_notice_pending;
}

esp_err_t sv_boot_health_acknowledge_recovery_notice(void)
{
    if(!s_health.recovery_notice_pending) {
        return ESP_OK;
    }

    if(s_health.invalid_fingerprint_valid) {
        const esp_err_t result = acknowledge_invalid_fingerprint();
        if(result != ESP_OK) {
            ESP_LOGW(TAG, "Could not persist recovery notice: %s", esp_err_to_name(result));
            return result;
        }
    }

    if(s_health.recovery_attempt_valid) {
        const esp_err_t result = sv_ota_attempt_record_acknowledge(
            s_health.recovery_attempt_sequence);
        if(result != ESP_OK) {
            ESP_LOGW(TAG,
                     "Could not persist OTA recovery attempt %lu: %s",
                     (unsigned long)s_health.recovery_attempt_sequence,
                     esp_err_to_name(result));
            return result;
        }
    }

    s_health.recovery_notice_pending = false;
#if CONFIG_DEBUG_LOG_ENABLE
    ESP_LOGI(TAG, "SVDBG:OTA recovery notice acknowledged");
#endif
    return ESP_OK;
}
