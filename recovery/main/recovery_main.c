#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "nvs_flash.h"
#include "driver/gpio.h"

#include "recovery_protocol.h"
#include "recovery_display.h"
#include "recovery_usb.h"
#include "usb_ota_session_runtime.h"
#include "usb_device_diag.h"

static const char *TAG = "sv_recovery";

static void validate_diagnostic_ota_slot(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if(running == NULL || running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        return;
    }

    esp_ota_img_states_t state;
    if(esp_ota_get_state_partition(running, &state) == ESP_OK &&
       state == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
        ESP_LOGI(TAG, "Validated diagnostic Recovery OTA slot %s", running->label);
    }
}

static void initialize_nvs(void)
{
    esp_err_t result = nvs_flash_init();
    if(result == ESP_ERR_NVS_NO_FREE_PAGES ||
       result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(result);
}

static bool external_update_active(void) { return false; }

void app_main(void)
{
#if CONFIG_SLASHVIBE_RECOVERY_BOARD_REAL_V6
    /* Recovery only closes POGO. First preloads low-altitude, then releases USJ pad by gpio_config.
     * This initial state takes effect from app_main, and cannot replace the hardware pull-down during the ROM/reset phase. */
    ESP_ERROR_CHECK(gpio_set_level(CONFIG_SLASHVIBE_POGO_EN_GPIO, 0));
    const gpio_config_t pogo_off = {
        .pin_bit_mask = 1ULL << CONFIG_SLASHVIBE_POGO_EN_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&pogo_off));
#endif
    initialize_nvs();
    validate_diagnostic_ota_slot();
    const sv_ota_session_platform_t ota_platform = {
        .write_line = usb_device_diag_ota_log,
        .write_formatted = usb_device_diag_ota_logf,
        .external_update_active = external_update_active,
    };
    ESP_ERROR_CHECK(usb_ota_session_runtime_init(&ota_platform));
    esp_err_t display_result = slashvibe_recovery_display_init();
    if(display_result != ESP_OK) {
        ESP_LOGE(TAG, "Recovery display unavailable; continuing headless: %s",
                 esp_err_to_name(display_result));
    }
    usb_ota_session_runtime_set_event_callback(
        slashvibe_recovery_display_ota_event, NULL);
    slashvibe_recovery_protocol_init();
    ESP_ERROR_CHECK(slashvibe_recovery_usb_start());
    slashvibe_recovery_display_set_usb_ready();

    ESP_LOGI(TAG, "Recovery CDC/OTA service ready");
    while(true) {
        slashvibe_recovery_usb_poll();
        slashvibe_recovery_protocol_poll();
        slashvibe_recovery_display_poll();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}
