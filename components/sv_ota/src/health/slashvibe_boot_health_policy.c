#include "slashvibe_boot_health_policy.h"

#include <stddef.h>

static bool boot_health_ready(const sv_boot_health_policy_input_t *input)
{
    return input->main_display_started && input->ui_runtime_started &&
           input->tinyusb_installed && !input->ota_active &&
           !input->resource_verification_blocked;
}

sv_boot_health_action_t sv_boot_health_policy_evaluate(
    const sv_boot_health_policy_input_t *input)
{
    if(input == NULL || !input->pending_verify) {
        return SV_BOOT_HEALTH_ACTION_NONE;
    }

    if(input->fault_injection_enabled && input->fault_restart_window_elapsed) {
        return SV_BOOT_HEALTH_ACTION_RESTART_FOR_TEST;
    }

    /* Fault injection must remain pending until the test restart window arrives. */
    if(!input->fault_injection_enabled && boot_health_ready(input)) {
        return SV_BOOT_HEALTH_ACTION_CONFIRM;
    }

    if(input->confirmation_deadline_elapsed) {
        return SV_BOOT_HEALTH_ACTION_ROLLBACK;
    }

    return SV_BOOT_HEALTH_ACTION_WAIT;
}

sv_boot_health_recovery_action_t sv_boot_health_recovery_policy_evaluate(
    const sv_boot_health_recovery_input_t *input)
{
    if(input == NULL || !input->invalid_image_present) {
        return SV_BOOT_HEALTH_RECOVERY_NONE;
    }

    if(input->attempt_record_present) {
        if(input->attempted_image_running) {
            return SV_BOOT_HEALTH_RECOVERY_NONE;
        }
        if(input->invalid_image_matches_attempt) {
            return input->attempt_acknowledged
                       ? SV_BOOT_HEALTH_RECOVERY_NONE
                       : SV_BOOT_HEALTH_RECOVERY_UPDATE_ATTEMPT;
        }
    }

    return input->legacy_image_acknowledged
               ? SV_BOOT_HEALTH_RECOVERY_NONE
               : SV_BOOT_HEALTH_RECOVERY_LEGACY_IMAGE;
}
