#include "usb_cdc_dispatcher.h"
#include "usb_cdc_runtime.h"
#include "sv_usb_hdlc.h"
#include "hostlink/ctl1_cdc.h"

#include <stdbool.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define USB_CDC_BUFFER_ATTR EXT_RAM_BSS_ATTR
#else
#define USB_CDC_BUFFER_ATTR
#endif

#include "slashvibe_hostlink.h"
#include "usb_ota_session_runtime.h"
#include "slashvibe_rx_uart_ota_bridge.h"
#include "slashvibe_tx_usb_ota_bridge.h"

static USB_CDC_BUFFER_ATTR char s_debug_command[SV_USB_PAYLOAD_MAX + 1];
static bool s_hostlink_enabled;
static sv_hostlink_app_config_t s_config;
static usb_cdc_dispatcher_ops_t s_ops;

static bool usb_cdc_dispatch_early_maintenance_line(const char *line)
{
    return strcmp(line, "SVDBG:ID") == 0 ||
           strcmp(line, "SVDBG:STATUS") == 0 || strcmp(line, "SVDBG:STATUS OTA") == 0 ||
           strcmp(line, "SVDBG:HEALTH") == 0 ||
           strcmp(line, "SVDBG:RESTART") == 0;
}

static void dispatch_frame(uint8_t address, const uint8_t *data, size_t size, void *ctx)
{
    if(*(const uint32_t *)ctx != usb_cdc_runtime_connection_generation()) return;
    if(address == SV_USB_DEVICE) {
        if(s_hostlink_enabled) slashvibe_hostlink_device_frame(data, size);
        return;
    }
    if(address == SV_USB_CONTROL_MESSAGE) {
        usb_ctl1_receive(data, size);
        return;
    }
    if(address == SV_USB_MAINTENANCE) {
        s_ops.maintenance(data, size);
        return;
    }
    if(address != SV_USB_DEBUG || !size || size >= sizeof(s_debug_command) ||
       memchr(data, 0, size) || memchr(data, '\r', size) || memchr(data, '\n', size)) return;
    memcpy(s_debug_command, data, size);
    s_debug_command[size] = 0;
    if(strncmp(s_debug_command, "SVDBG:", 6) == 0 &&
       (s_hostlink_enabled || usb_cdc_dispatch_early_maintenance_line(s_debug_command)))
        (void)s_ops.debug_line(s_debug_command);
}

esp_err_t usb_cdc_dispatcher_init_early_maintenance(sv_hostlink_app_config_t config,
                                          const usb_cdc_dispatcher_ops_t *ops)
{
    if(ops == NULL || ops->debug_line == NULL || ops->maintenance == NULL ||
       ops->maintenance_timeout == NULL || ops->binary_reset == NULL || ops->binary_early_maintenance_only == NULL ||
       ops->binary_enable_hostlink == NULL ||
       ops->hall_poll == NULL || ops->tx_upgrade_poll == NULL ||
       ops->set_periodic_suppressed == NULL) return ESP_ERR_INVALID_ARG;
    if(!usb_ctl1_platform_ready()) return ESP_ERR_INVALID_STATE;
    if(s_ops.debug_line != NULL) {
        if(s_ops.debug_line != ops->debug_line ||
           s_ops.maintenance != ops->maintenance ||
           s_ops.maintenance_timeout != ops->maintenance_timeout ||
           s_ops.binary_reset != ops->binary_reset ||
           s_ops.binary_early_maintenance_only != ops->binary_early_maintenance_only ||
           s_ops.binary_enable_hostlink != ops->binary_enable_hostlink ||
           s_ops.hall_poll != ops->hall_poll ||
           s_ops.tx_upgrade_poll != ops->tx_upgrade_poll ||
           s_ops.set_periodic_suppressed != ops->set_periodic_suppressed) return ESP_ERR_INVALID_STATE;
    } else {
        s_ops = *ops;
    }
    s_config = config;
    usb_ctl1_reset();
    s_hostlink_enabled = false;
    sv_usb_hdlc_reset();
    s_ops.binary_reset();
    s_ops.binary_early_maintenance_only(true);
    return ESP_OK;
}

bool usb_cdc_dispatcher_try_enable_hostlink(void)
{
    if(s_hostlink_enabled) return true;
    if(!s_ops.binary_enable_hostlink()) return false;
    slashvibe_hostlink_init(s_config);
    s_hostlink_enabled = true;
    return true;
}

void usb_cdc_dispatcher_disconnect(void)
{
    slashvibe_rx_uart_ota_bridge_disconnect();
    slashvibe_tx_usb_ota_bridge_disconnect();
    if(usb_ota_session_runtime_is_active()) usb_ota_session_runtime_abort_with_event();
    s_ops.set_periodic_suppressed(false);
    usb_ctl1_reset();
    sv_usb_hdlc_reset();
    s_ops.binary_reset();
    if(s_hostlink_enabled) slashvibe_hostlink_cdc_disconnected();
}

void usb_cdc_dispatcher_hostlink_timeout(void)
{
    if(s_hostlink_enabled) slashvibe_hostlink_cdc_timed_out();
}

void usb_cdc_dispatcher_set_suspended(bool suspended)
{
    if(s_hostlink_enabled) slashvibe_hostlink_cdc_set_suspended(suspended);
}

void usb_cdc_dispatcher_process_bytes(const uint8_t *data, size_t len, void *user_ctx)
{
    (void)user_ctx;

    if(data == NULL || len == 0) {
        return;
    }
    uint32_t generation = usb_cdc_runtime_request_generation();
    sv_usb_hdlc_receive(data, len, dispatch_frame, &generation);
}

void usb_cdc_dispatcher_poll(void *user_ctx)
{
    (void)user_ctx;
    if(s_hostlink_enabled) {
        s_ops.hall_poll();
    }
    s_ops.tx_upgrade_poll();
    (void)usb_ctl1_poll();
    if(usb_ota_session_runtime_abort_if_timed_out()) {
        s_ops.maintenance_timeout();
        s_ops.binary_reset();
        s_ops.set_periodic_suppressed(false);
    }
}
