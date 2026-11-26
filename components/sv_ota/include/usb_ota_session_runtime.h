#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "usb_ota_events.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool active;
    bool finished;
    size_t expected_size;
    size_t written;
    const char *partition;
} usb_ota_session_runtime_status_t;

/* The official startup connection is not provided by the application, as per the OTA policy. The output uses the same serialization channel.
 * There must be boundaries; write_formatted uses the same variable parameter convention as printf.
 * external_update_active Only queries external maintenance occupied by conflicts with the local OTA.
 * Callbacks must not re-enter the session or resource transactions. */
typedef struct {
    void (*write_line)(const char *line);
    void (*write_formatted)(const char *format, ...);
    bool (*external_update_active)(void);
} sv_ota_session_platform_t;

/* In the startup layer, serial calls are performed before concurrent access; all required entries are copied.
 * The same entry can be initialized repeatedly without being replaced after execution. Failures can be retried.
 * Other operations must be used after the initialization is successful, except for is_active/get_status.
 * The writing, ending, and resource handling operations are serially called by the same maintenance worker.
 * Only the submission statement is provided, and it does not prove that the host has received it or that the firmware health confirmation is successful. */
esp_err_t usb_ota_session_runtime_init(const sv_ota_session_platform_t *platform);
void usb_ota_session_runtime_set_event_callback(usb_ota_event_cb_t cb, void *user);
bool usb_ota_session_runtime_is_active(void);
void usb_ota_session_runtime_get_status(usb_ota_session_runtime_status_t *status);
void usb_ota_session_runtime_reset(void);
void usb_ota_session_runtime_abort_with_event(void);
bool usb_ota_session_runtime_abort_if_timed_out(void);
bool usb_ota_session_runtime_begin(size_t expected_size,
                                   const uint8_t *expected_sha,
                                   size_t expected_sha_len);
bool usb_ota_session_runtime_write_chunk(size_t offset,
                                         const uint8_t *data,
                                         size_t len);
bool usb_ota_session_runtime_finish(void);
void usb_ota_session_runtime_report_boot_state(void);

#ifdef SLASHVIBE_UI_ASSET_OTA
#include "esp_partition.h"
bool usb_ota_session_runtime_prepare_assets(size_t size, const esp_partition_t *app);
bool usb_ota_session_runtime_assets_progress(size_t written, bool verifying);
#endif

#ifdef __cplusplus
}
#endif
