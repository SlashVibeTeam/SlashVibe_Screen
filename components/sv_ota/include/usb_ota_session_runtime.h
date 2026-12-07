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

/* Startup supplies the OTA platform callbacks. Use the existing serialized channel for output.
 * Keep output bounded. The write_formatted callback uses printf-style variadic arguments.
 * The external_update_active callback checks for external maintenance that conflicts with Screen OTA.
 * Callbacks must not reenter the session. */
typedef struct {
    void (*write_line)(const char *line);
    void (*write_formatted)(const char *format, ...);
    bool (*external_update_active)(void);
} sv_ota_session_platform_t;

/* Call serially during startup before concurrent access. Copies all required callbacks.
 * Retries and repeated initialization must use the same callbacks.
 * Only is_active and get_status may be called before successful initialization.
 * The same maintenance worker serializes writes and completion.
 * Output reports submission only. Host receipt and firmware health require separate confirmation. */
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


#ifdef __cplusplus
}
#endif
