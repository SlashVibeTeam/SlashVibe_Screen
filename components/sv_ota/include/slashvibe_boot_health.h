#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *running_partition;
    const char *running_state;
    const char *last_invalid_partition;
    bool initialized;
    bool pending_verify;
    bool monitor_started;
    bool recovery_detected;
    bool recovery_notice_pending;
} sv_boot_health_status_t;

typedef struct {
    bool main_display_started;
    bool ui_runtime_started;
    bool tinyusb_installed;
} sv_boot_health_readiness_t;

typedef struct {
    void *context;
    /* Monitor task queries; fill the snapshot at once, bounded and concurrent-safe. Do not operate on LVGL. */
    void (*read_readiness)(sv_boot_health_readiness_t *out, void *context);
    /* When the resource OTA is enabled, it is required. The semantics are the same as the read-only ready callback for resource startup checks. */
    bool (*resources_ready)(const char *partition, void *context);
} sv_boot_health_platform_t;

/* After the OTA session platform is initialized, it is called serially in the startup layer; the first binding is saved, and the context remains valid.
 * Duplications of the same binding have no effect, and no running monitoring or persistence checks are reset. */
esp_err_t sv_boot_health_init(const sv_boot_health_platform_t *platform);
esp_err_t sv_boot_health_start_monitor(void);
void sv_boot_health_get_status(sv_boot_health_status_t *status);
bool sv_boot_health_recovery_notice_pending(void);
esp_err_t sv_boot_health_acknowledge_recovery_notice(void);

#ifdef __cplusplus
}
#endif
