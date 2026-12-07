#pragma once

#include "esp_err.h"
#include "sv_settings_values.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Only the service creation or update of the Flash configuration is set. The original value is retained in case of read failure. */
sv_settings_t sv_settings_defaults(void);
esp_err_t sv_settings_load(sv_settings_t *out);
esp_err_t sv_settings_save(const sv_settings_t *settings);

typedef enum {
    SV_SETTINGS_STORAGE_PENDING,
    SV_SETTINGS_STORAGE_STORED,
    SV_SETTINGS_STORAGE_FAILED,
    SV_SETTINGS_STORAGE_UNKNOWN,
} sv_settings_persistence_t;

typedef struct {
    sv_settings_t snapshot;
    sv_settings_persistence_t persistence;
    bool runtime_consistent; /* false after a failed hardware rollback */
    bool supports_speaker_volume;
    uint32_t load_errors;
    uint32_t save_errors;
} sv_settings_view_t;

const char *sv_settings_persistence_name(sv_settings_persistence_t state);

/* Snapshot and persistence are observed under the same lock. */
esp_err_t sv_settings_read_view(sv_settings_view_t *out, uint32_t timeout_ms);
/* Worker context: may apply hardware, but never waits for an NVS write.
 * A speaker volume patch must contain only that field.
 * The caller owns deduplication. Read the same revision to confirm persistence. */
sv_settings_sync_status_t sv_settings_apply_deferred(uint32_t expected_revision,
    uint32_t mask, const sv_settings_t *values, sv_settings_view_t *out);

#ifdef __cplusplus
}
#endif
