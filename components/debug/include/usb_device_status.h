#pragma once

#include "slashvibe_device_command.h"

typedef struct {
    void (*identity)(slashvibe_device_command_status_t *status);
    void (*runtime)(sv_device_query_t query, slashvibe_device_command_status_t *status);
} sv_device_status_platform_t;
/* The startup layer is responsible for accessing the compilation identity and the platform's read-only state; the callback is copied and remains unbound during operation. */

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t sv_device_status_configure(const sv_device_status_platform_t *platform);

const char *usb_device_status_reset_name(void);
void usb_device_status_get(sv_device_query_t query, slashvibe_device_command_status_t *status, void *user_ctx);

#ifdef __cplusplus
}
#endif
