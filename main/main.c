#include "esp_check.h"
#include "esp_log.h"
#include "bsp/pogo_power.h"
#include "slashvibe_app_runtime.h"
#include "slashvibe_board_boot.h"
#include "slashvibe_boot_health.h"
#include "ota/boot_health_bindings.h"
#include "slashvibe_boot_services.h"
#include "slashvibe_boot_timeline.h"

static const char *TAG = "main";

void app_main(void)
{
    /* Keep the software-reset interval dark. This runs before NVS, boot
     * health, USB recovery and display initialization so a stale PWM level
     * cannot expose an uncommitted panel frame. */
    (void)sv_board_boot_main_lcd_backlight_set(false);
    sv_boot_timeline_reset();

    const esp_err_t pogo_error = board_pogo_power_init();
    if(pogo_error != ESP_OK) {
        ESP_LOGE(TAG, "POGO power initialization failed closed: %s", esp_err_to_name(pogo_error));
    }
    sv_boot_timeline_mark("pogo_ready");

    sv_board_boot_run_minimal_gpio_heartbeat();

    sv_boot_services_prepare();
    sv_boot_timeline_mark("services_prepared");
    ESP_ERROR_CHECK(sv_boot_health_platform_init());
    ESP_ERROR_CHECK(sv_boot_health_start_monitor());
    sv_boot_timeline_mark("health_ready");
    const esp_err_t recovery_start_result = sv_boot_services_start_recovery();
    if(recovery_start_result != ESP_OK) {
        ESP_LOGE(TAG,
                 "recovery USB task unavailable: %s",
                 esp_err_to_name(recovery_start_result));
    }

    sv_boot_health_status_t boot_health_status = {0};
    sv_boot_health_get_status(&boot_health_status);
    esp_err_t recovery_ready_result = recovery_start_result;
    if(boot_health_status.pending_verify && recovery_ready_result == ESP_OK) {
        /* A pending image must expose its recovery/control plane before the
         * display pipeline allocates shared DMA-capable memory. */
        recovery_ready_result = sv_boot_services_wait_for_recovery();
        if(recovery_ready_result != ESP_OK) {
            ESP_LOGE(TAG,
                     "pending OTA image could not start recovery USB: %s",
                     esp_err_to_name(recovery_ready_result));
        }
    }

    const esp_err_t app_result =
        !boot_health_status.pending_verify || recovery_ready_result == ESP_OK
        ? sv_app_runtime_start()
        : recovery_ready_result;
    if(app_result != ESP_OK) {
        ESP_LOGE(TAG,
                 "application runtime unavailable; recovery services remain active: %s",
                 esp_err_to_name(app_result));
    }
}
