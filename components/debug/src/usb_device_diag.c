#include "usb_device_diag.h"
#include <stdatomic.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"


#if CONFIG_DEBUG_LOG_ENABLE
static const char *TAG = "usb_diag";
#endif
static char s_diag_stage[128] = "boot";
static atomic_bool s_periodic_cdc_suppressed;

#if CONFIG_DEBUG_LOG_ENABLE
void usb_device_diag_local(const char *fmt, ...)
{
    char text[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    ESP_LOGI(TAG, "SVDBG:%s", text);
}
#endif

void usb_device_diag_set_periodic_cdc_suppressed(bool suppressed)
{
    atomic_store(&s_periodic_cdc_suppressed, suppressed);
}

bool usb_device_diag_periodic_cdc_suppressed(void)
{
    return s_periodic_cdc_suppressed;
}


void usb_device_diag_set_stage(const char *stage)
{
    if(stage == NULL) {
        return;
    }

    strlcpy(s_diag_stage, stage, sizeof(s_diag_stage));
#if CONFIG_DEBUG_LOG_ENABLE
    const char *separator = strstr(stage, ": ");
    if(separator) usb_device_diag_local("%.*s %s", (int)(separator - stage), stage, separator + 2);
    else usb_device_diag_local("%s", stage);
#endif
}


const char *usb_device_diag_get_stage(void)
{
    return s_diag_stage;
}

/* The maintenance adapter emits typed transaction results after the runtime
 * has committed. Intermediate flash messages stay on the device. */
void usb_device_diag_ota_log(const char *line)
{
    usb_device_diag_local("OTA %s", line);
}

void usb_device_diag_ota_logf(const char *format, ...)
{
#if CONFIG_DEBUG_LOG_ENABLE
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    usb_device_diag_ota_log(message);
#else
    (void)format;
#endif
}
