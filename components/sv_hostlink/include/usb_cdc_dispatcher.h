#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sv_hostlink_app_config.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*debug_line)(const char *line);
    void (*maintenance)(const uint8_t *body, size_t size);
    void (*maintenance_timeout)(void);
    void (*binary_reset)(void);
    void (*binary_recovery_only)(bool enabled);
    bool (*binary_enable_hostlink)(void);
    void (*hall_poll)(void);
    void (*tx_upgrade_poll)(void);
    void (*set_periodic_suppressed)(bool suppressed);
} usb_cdc_dispatcher_ops_t;
/* The initialization of the serial layer is performed, and the entry table is copied. The same set of entries can be reattempted, and binding is prohibited. All subsequent entries belong to the same CDC RX owner.
 * The callback should not register a second reader/writer, and the initialization should not be rerun during operation. */
esp_err_t usb_cdc_dispatcher_init_recovery(sv_hostlink_app_config_t config,
                                          const usb_cdc_dispatcher_ops_t *ops);
bool usb_cdc_dispatcher_try_enable_hostlink(void);
void usb_cdc_dispatcher_disconnect(void);
void usb_cdc_dispatcher_set_suspended(bool suspended);
void usb_cdc_dispatcher_hostlink_timeout(void);
void usb_cdc_dispatcher_process_bytes(const uint8_t *data, size_t len, void *user_ctx);
void usb_cdc_dispatcher_poll(void *user_ctx);

#ifdef __cplusplus
}
#endif
