#include "slashvibe_brightness_runtime.h"

#include <stdatomic.h>

#include "bsp/display.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "slashvibe_settings_brightness.h"

enum { BRIGHTNESS_LOCK_TIMEOUT_MS = 25 };

static portMUX_TYPE s_mutex_init_lock = portMUX_INITIALIZER_UNLOCKED;
static StaticSemaphore_t s_mutex_storage;
static SemaphoreHandle_t s_mutex;
static atomic_bool s_has_desired;
static atomic_uint s_desired = SV_SETTINGS_BRIGHTNESS_DEFAULT_PERCENT;
static atomic_bool s_host_asleep;
static bool s_blank_applied;

static bool valid_brightness(int value)
{
    return value >= SV_SETTINGS_BRIGHTNESS_MIN_PERCENT &&
           value <= SV_SETTINGS_BRIGHTNESS_MAX_PERCENT;
}

static esp_err_t brightness_lock(void)
{
    taskENTER_CRITICAL(&s_mutex_init_lock);
    if(s_mutex == NULL) s_mutex = xSemaphoreCreateMutexStatic(&s_mutex_storage);
    SemaphoreHandle_t mutex = s_mutex;
    taskEXIT_CRITICAL(&s_mutex_init_lock);
    if(mutex == NULL) return ESP_ERR_NO_MEM;
    return xSemaphoreTake(mutex, pdMS_TO_TICKS(BRIGHTNESS_LOCK_TIMEOUT_MS)) == pdTRUE ?
           ESP_OK : ESP_ERR_TIMEOUT;
}

static void capture_desired_if_needed(bool allow_default)
{
    if(atomic_load_explicit(&s_has_desired, memory_order_acquire)) return;
    const int actual = bsp_display_brightness_get();
    if(!valid_brightness(actual) && !allow_default) return;
    atomic_store_explicit(&s_desired,
        valid_brightness(actual) ? (unsigned)actual : SV_SETTINGS_BRIGHTNESS_DEFAULT_PERCENT,
        memory_order_release);
    atomic_store_explicit(&s_has_desired, true, memory_order_release);
}

esp_err_t sv_brightness_runtime_apply(uint8_t brightness_percent)
{
    if(!valid_brightness(brightness_percent)) return ESP_ERR_INVALID_ARG;
    esp_err_t result = brightness_lock();
    if(result != ESP_OK) return result;
    const bool asleep = atomic_load_explicit(&s_host_asleep, memory_order_acquire);
    capture_desired_if_needed(asleep);
    if(asleep) {
        if(!s_blank_applied) {
            result = bsp_display_brightness_set(0);
            s_blank_applied = result == ESP_OK;
        }
    } else {
        result = bsp_display_brightness_set((int)brightness_percent);
    }
    if(result == ESP_OK) {
        atomic_store_explicit(&s_desired, brightness_percent, memory_order_release);
        atomic_store_explicit(&s_has_desired, true, memory_order_release);
    }
    (void)xSemaphoreGive(s_mutex);
    return result;
}

esp_err_t sv_brightness_runtime_set_host_display_asleep(bool asleep)
{
    esp_err_t result = brightness_lock();
    if(result != ESP_OK) return result;
    if(asleep) {
        capture_desired_if_needed(true);
        atomic_store_explicit(&s_host_asleep, true, memory_order_release);
        if(!s_blank_applied) {
            result = bsp_display_brightness_set(0);
            s_blank_applied = result == ESP_OK;
        }
    } else if(atomic_load_explicit(&s_host_asleep, memory_order_acquire)) {
        const unsigned desired = atomic_load_explicit(&s_desired, memory_order_acquire);
        result = bsp_display_brightness_set((int)desired);
        if(result == ESP_OK) {
            atomic_store_explicit(&s_host_asleep, false, memory_order_release);
            s_blank_applied = false;
        } else {
            /* BSP may update the cache before reporting hardware errors; it cannot be assumed that the backlight is still zero before retrying. */
            s_blank_applied = false;
        }
    }
    (void)xSemaphoreGive(s_mutex);
    return result;
}

uint8_t sv_brightness_runtime_current(void)
{
    if(atomic_load_explicit(&s_has_desired, memory_order_acquire)) {
        return (uint8_t)atomic_load_explicit(&s_desired, memory_order_acquire);
    }
    const int actual = bsp_display_brightness_get();
    return valid_brightness(actual) ? (uint8_t)actual : SV_SETTINGS_BRIGHTNESS_DEFAULT_PERCENT;
}

int sv_brightness_runtime_actual(void)
{
    return bsp_display_brightness_get();
}
