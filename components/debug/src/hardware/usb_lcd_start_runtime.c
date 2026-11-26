#include "sv_debug_usb.h"
#include "usb_lcd_start_runtime.h"
#include "main_lcd_debug.h"
#include "small_spi_lcd.h"
#include "usb_device_diag.h"
#include "usb_cdc_runtime.h"
#include "bsp/usb_device.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static atomic_bool s_small_busy, s_main_busy;
static char s_main_profile[16];
static uint32_t s_main_generation, s_small_generation;

static void report(uint32_t generation, const char *format, const char *profile, esp_err_t result)
{
    char line[192];
    int length = snprintf(line, sizeof(line), format, profile, esp_err_to_name(result));
    if(length < 0 || (size_t)length >= sizeof(line)) {
        ESP_LOGW("lcd_start", "result line overflow");
        return;
    }
    esp_err_t sent = sv_debug_usb_reply_bound(line, generation, 100);
    if(sent != ESP_OK) ESP_LOGW("lcd_start", "result unavailable: %s", esp_err_to_name(sent));
}
static void usb_lcd_start_runtime_small_task(void *unused)
{
    (void)unused;
    const uint32_t generation = s_small_generation;
    const bool current = generation == usb_cdc_runtime_connection_generation();
    if(current) usb_device_diag_set_stage("LCD: start requested");
    esp_err_t result = current ? small_spi_lcd_start() : ESP_ERR_INVALID_STATE;
    report(generation, "SVDBG:LCD START %s%s", "", result);
    if(current) usb_device_diag_set_stage(result == ESP_OK ? "LCD: small started" : "LCD: small start failed");
    atomic_store_explicit(&s_small_busy, false, memory_order_release);
    vTaskDelete(NULL);
}
static void usb_lcd_start_runtime_main_task(void *unused)
{
    (void)unused;
    const uint32_t generation = s_main_generation;
    char profile[sizeof(s_main_profile)];
    memcpy(profile, s_main_profile, sizeof(profile));
    esp_err_t result = generation == usb_cdc_runtime_connection_generation() ?
        main_lcd_debug_start_profile(profile) : ESP_ERR_INVALID_STATE;
    report(generation, "SVDBG:MAIN START %s %s", profile, result);
    atomic_store_explicit(&s_main_busy, false, memory_order_release);
    vTaskDelete(NULL);
}
bool usb_lcd_start_runtime_is_main_busy(void)
{
    return atomic_load_explicit(&s_main_busy, memory_order_acquire);
}
esp_err_t usb_lcd_start_runtime_queue_main(const char *profile)
{
    if(!profile) profile = CONFIG_SLASHVIBE_MAIN_LCD_DEFAULT_START_PROFILE;
    size_t length = 0;
    while(length < sizeof(s_main_profile) && profile[length]) ++length;
    if(length >= sizeof(s_main_profile)) return ESP_ERR_INVALID_ARG;
    bool expected = false;
    if(!atomic_compare_exchange_strong_explicit(&s_main_busy, &expected, true, memory_order_acq_rel, memory_order_acquire))
        return ESP_ERR_NOT_FINISHED;
    memcpy(s_main_profile, profile, length + 1);
    s_main_generation = usb_cdc_runtime_connection_generation();
    if(xTaskCreate(usb_lcd_start_runtime_main_task, "usb_main_lcd", 8192, NULL, 6, NULL) != pdPASS) {
        atomic_store_explicit(&s_main_busy, false, memory_order_release);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
bool usb_lcd_start_runtime_is_small_busy(void)
{
    return atomic_load_explicit(&s_small_busy, memory_order_acquire);
}
esp_err_t usb_lcd_start_runtime_queue_small(void)
{
    bool expected = false;
    if(!atomic_compare_exchange_strong_explicit(&s_small_busy, &expected, true, memory_order_acq_rel, memory_order_acquire))
        return ESP_ERR_NOT_FINISHED;
    s_small_generation = usb_cdc_runtime_connection_generation();
    if(xTaskCreate(usb_lcd_start_runtime_small_task, "usb_lcd_start", 6144, NULL, 6, NULL) != pdPASS) {
        atomic_store_explicit(&s_small_busy, false, memory_order_release);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
