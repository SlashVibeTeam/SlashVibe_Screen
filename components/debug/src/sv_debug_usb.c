#include "sv_debug_usb.h"
#include "hostlink/usb_frame_tx.h"
#include "usb_cdc_runtime.h"
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

esp_err_t sv_debug_usb_reply_bound(const char *line, uint32_t generation, uint32_t timeout_ms)
{
    if(!line) return ESP_ERR_INVALID_ARG;
    size_t len = strlen(line);
    return sv_usb_frame_write(SV_USB_DEBUG, line, len, generation, timeout_ms);
}

bool sv_debug_usb_reply(const char *line)
{
    uint32_t generation = usb_cdc_runtime_connection_generation();
    return sv_debug_usb_reply_bound(line, generation, 100) == ESP_OK;
}

void sv_debug_usb_printf(const char *format, ...)
{
    char line[512];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if(n >= 0 && (size_t)n < sizeof(line)) (void)sv_debug_usb_reply(line);
}
