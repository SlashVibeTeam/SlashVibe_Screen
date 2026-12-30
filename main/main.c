#include "esp_check.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "bsp/pogo_power.h"
#include "slashvibe_app_runtime.h"
#include "slashvibe_board_boot.h"
#include "slashvibe_boot_health.h"
#include "ota/boot_health_bindings.h"
#include "slashvibe_boot_services.h"
#include "slashvibe_boot_timeline.h"
#include "sv_partition_layout.h"

static const char *TAG = "main";

static void rollback_pending_image(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if(running == NULL || esp_ota_get_state_partition(running, &state) != ESP_OK ||
       state != ESP_OTA_IMG_PENDING_VERIFY) return;

    const esp_err_t error = esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP_LOGE(TAG, "Boot rollback request failed: %s; restarting pending image", esp_err_to_name(error));
    esp_restart();
}

void app_main(void)
{
    /* Keep the software-reset interval dark. This runs before NVS, boot
     * health, early USB and display initialization so a stale PWM level
     * cannot expose an uncommitted panel frame. */
    (void)sv_board_boot_main_lcd_backlight_set(false);
    sv_boot_timeline_reset();

    const esp_err_t layout_error = sv_partition_layout_init();
    if(layout_error != ESP_OK) {
        ESP_LOGE(TAG, "%s partition layout check failed: %s; ROM installation required",
                 CONFIG_SLASHVIBE_BOARD_PROFILE_NAME, esp_err_to_name(layout_error));
        rollback_pending_image();
        return;
    }

    const esp_err_t pogo_error = board_pogo_power_init();
    if(pogo_error != ESP_OK) {
        ESP_LOGE(TAG, "POGO power initialization failed closed: %s", esp_err_to_name(pogo_error));
    }
    sv_boot_timeline_mark("pogo_ready");

    sv_board_boot_run_minimal_gpio_heartbeat();

    if(sv_boot_services_prepare() != ESP_OK) {
        rollback_pending_image();
        return;
    }
    sv_boot_timeline_mark("services_prepared");
    ESP_ERROR_CHECK(sv_boot_health_platform_init());
    ESP_ERROR_CHECK(sv_boot_health_start_monitor());
    sv_boot_timeline_mark("health_ready");
    const esp_err_t early_usb_start_result = sv_boot_services_start_early_usb();
    if(early_usb_start_result != ESP_OK) {
        ESP_LOGE(TAG,
                 "early USB task unavailable: %s",
                 esp_err_to_name(early_usb_start_result));
    }

    sv_boot_health_status_t boot_health_status = {0};
    sv_boot_health_get_status(&boot_health_status);
    esp_err_t early_usb_ready_result = early_usb_start_result;
    if(boot_health_status.pending_verify && early_usb_ready_result == ESP_OK) {
        /* A pending image must expose its USB maintenance before the
         * display pipeline allocates shared DMA-capable memory. */
        early_usb_ready_result = sv_boot_services_wait_for_early_usb();
        if(early_usb_ready_result != ESP_OK) {
            ESP_LOGE(TAG,
                     "pending OTA image could not start early USB: %s",
                     esp_err_to_name(early_usb_ready_result));
        }
    }

    const esp_err_t app_result =
        !boot_health_status.pending_verify || early_usb_ready_result == ESP_OK
        ? sv_app_runtime_start()
        : early_usb_ready_result;
    if(app_result != ESP_OK) {
        ESP_LOGE(TAG,
                 "application runtime unavailable; USB maintenance remains available: %s",
                 esp_err_to_name(app_result));
    }
}
