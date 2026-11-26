#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SV_BOOT_HEALTH_DEADLINE_MS 20000U

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_BOOT_HEALTH_ACTION_NONE = 0,
    SV_BOOT_HEALTH_ACTION_WAIT,
    SV_BOOT_HEALTH_ACTION_CONFIRM,
    SV_BOOT_HEALTH_ACTION_ROLLBACK,
    SV_BOOT_HEALTH_ACTION_RESTART_FOR_TEST,
} sv_boot_health_action_t;

typedef struct {
    bool pending_verify;
    bool fault_injection_enabled;
    bool fault_restart_window_elapsed;
    bool confirmation_deadline_elapsed;
    bool main_display_started;
    bool ui_runtime_started;
    bool tinyusb_installed;
    bool ota_active;
    bool resource_verification_blocked;
} sv_boot_health_policy_input_t;

typedef enum {
    SV_BOOT_HEALTH_RECOVERY_NONE = 0,
    SV_BOOT_HEALTH_RECOVERY_UPDATE_ATTEMPT,
    SV_BOOT_HEALTH_RECOVERY_LEGACY_IMAGE,
} sv_boot_health_recovery_action_t;

typedef struct {
    bool invalid_image_present;
    bool attempt_record_present;
    bool attempted_image_running;
    bool invalid_image_matches_attempt;
    bool attempt_acknowledged;
    bool legacy_image_acknowledged;
} sv_boot_health_recovery_input_t;

sv_boot_health_action_t sv_boot_health_policy_evaluate(
    const sv_boot_health_policy_input_t *input);
sv_boot_health_recovery_action_t sv_boot_health_recovery_policy_evaluate(
    const sv_boot_health_recovery_input_t *input);

#ifdef __cplusplus
}
#endif
