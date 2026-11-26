#include "bsp/pogo_power.h"

#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_intr_alloc.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#if CONFIG_SLASHVIBE_POGO_POWER_ENABLE

#define POGO_EN_GPIO ((gpio_num_t)CONFIG_SLASHVIBE_POGO_EN_GPIO)
#define POGO_FAULT_GPIO ((gpio_num_t)CONFIG_SLASHVIBE_POGO_FAULT_GPIO)
#define POGO_RETRY_DELAY_US INT64_C(3000000)
#define POGO_RETRY_POLL_US UINT64_C(10000)

static portMUX_TYPE s_pogo_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_initialized;
static volatile bool s_output_enabled;
static volatile bool s_fault_latched;
static int64_t s_retry_at_us;
static bool s_fault_pin_configured;
static bool s_init_attempted;
static esp_err_t s_init_result = ESP_ERR_INVALID_STATE;

/* The caller holds s_pogo_lock; the ISR path cannot rely on the flash or timer command queue. */
static void IRAM_ATTR pogo_disable_and_latch_locked(void)
{
    (void)gpio_set_level(POGO_EN_GPIO, 0);
    if(!s_fault_latched) {
        s_retry_at_us = esp_timer_get_time() + POGO_RETRY_DELAY_US;
    }
    s_output_enabled = false;
    s_fault_latched = true;
}

static void IRAM_ATTR pogo_fault_isr(void *arg)
{
    (void)arg;
    portENTER_CRITICAL_ISR(&s_pogo_lock);
    pogo_disable_and_latch_locked();
    portEXIT_CRITICAL_ISR(&s_pogo_lock);
}

static void pogo_retry_timer(void *arg)
{
    (void)arg;
    portENTER_CRITICAL(&s_pogo_lock);
    if(s_initialized && s_fault_latched && esp_timer_get_time() >= s_retry_at_us) {
        if(gpio_get_level(POGO_FAULT_GPIO) == 0) {
            /* Maintain power-off status during faults, and wait another full 3 seconds for the next check. */
            s_retry_at_us = esp_timer_get_time() + POGO_RETRY_DELAY_US;
        } else {
            s_fault_latched = false;
            (void)gpio_set_level(POGO_EN_GPIO, 1);
            s_output_enabled = true;
            /* During the coverage enabled period, the FAULT has been lowered, but the interruption has not yet been processed. */
            if(gpio_get_level(POGO_FAULT_GPIO) == 0) {
                pogo_disable_and_latch_locked();
            }
        }
    }
    portEXIT_CRITICAL(&s_pogo_lock);
}

static esp_err_t pogo_init_fail_closed(esp_err_t error)
{
    portENTER_CRITICAL(&s_pogo_lock);
    (void)gpio_set_level(POGO_EN_GPIO, 0);
    s_initialized = false;
    s_output_enabled = false;
    portEXIT_CRITICAL(&s_pogo_lock);
    s_init_result = error;
    return error;
}

#endif

esp_err_t board_pogo_power_init(void)
{
#if !CONFIG_SLASHVIBE_POGO_POWER_ENABLE
    return ESP_OK;
#else
    if(s_init_attempted) {
        return s_init_result;
    }
    s_init_attempted = true;

    if(!GPIO_IS_VALID_OUTPUT_GPIO(POGO_EN_GPIO) || !GPIO_IS_VALID_GPIO(POGO_FAULT_GPIO) ||
       POGO_EN_GPIO == POGO_FAULT_GPIO) {
        return pogo_init_fail_closed(ESP_ERR_INVALID_ARG);
    }

    /* Preload the inactive level before switching the pin to output mode. */
    (void)gpio_set_level(POGO_EN_GPIO, 0);
    const gpio_config_t en_config = {
        .pin_bit_mask = 1ULL << POGO_EN_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t error = gpio_config(&en_config);
    if(error != ESP_OK) {
        return pogo_init_fail_closed(error);
    }
    (void)gpio_set_level(POGO_EN_GPIO, 0);

    const gpio_config_t fault_config = {
        .pin_bit_mask = 1ULL << POGO_FAULT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    error = gpio_config(&fault_config);
    if(error != ESP_OK) {
        return pogo_init_fail_closed(error);
    }
    s_fault_pin_configured = true;

    error = gpio_install_isr_service(ESP_INTR_FLAG_IRAM | ESP_INTR_FLAG_LOWMED);
    if(error != ESP_OK) {
        return pogo_init_fail_closed(error);
    }

    error = gpio_isr_handler_add(POGO_FAULT_GPIO, pogo_fault_isr, NULL);
    if(error != ESP_OK) {
        return pogo_init_fail_closed(error);
    }

    /* Cycle tasks only check the deadline. They do not start timers in the ISR and do not block the UI/USB.
     * The callback delay only prolongs the power outage duration; it does not result in additional recovery actions. */
    const esp_timer_create_args_t retry_timer_args = {
        .callback = pogo_retry_timer,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "pogo_retry",
        .skip_unhandled_events = true,
    };
    esp_timer_handle_t retry_timer = NULL;
    error = esp_timer_create(&retry_timer_args, &retry_timer);
    if(error != ESP_OK) {
        return pogo_init_fail_closed(error);
    }
    error = esp_timer_start_periodic(retry_timer, POGO_RETRY_POLL_US);
    if(error != ESP_OK) {
        (void)esp_timer_delete(retry_timer);
        return pogo_init_fail_closed(error);
    }

    portENTER_CRITICAL(&s_pogo_lock);
    s_initialized = true;
    if(gpio_get_level(POGO_FAULT_GPIO) == 0) {
        pogo_disable_and_latch_locked();
    } else if(!s_fault_latched) {
        (void)gpio_set_level(POGO_EN_GPIO, 1);
        s_output_enabled = true;
        if(gpio_get_level(POGO_FAULT_GPIO) == 0) {
            pogo_disable_and_latch_locked();
        }
    }
    portEXIT_CRITICAL(&s_pogo_lock);

    s_init_result = ESP_OK;
    return ESP_OK;
#endif
}

void board_pogo_power_get_status(board_pogo_power_status_t *status)
{
    if(status == NULL) {
        return;
    }

    memset(status, 0, sizeof(*status));
#if CONFIG_SLASHVIBE_POGO_POWER_ENABLE
    status->supported = true;
    status->en_gpio = (int)POGO_EN_GPIO;
    status->fault_gpio = (int)POGO_FAULT_GPIO;

    portENTER_CRITICAL(&s_pogo_lock);
    status->initialized = s_initialized;
    status->output_enabled = s_output_enabled;
    status->fault_latched = s_fault_latched;
    portEXIT_CRITICAL(&s_pogo_lock);

    status->fault_active = s_fault_pin_configured && gpio_get_level(POGO_FAULT_GPIO) == 0;
#else
    status->en_gpio = -1;
    status->fault_gpio = -1;
#endif
}
