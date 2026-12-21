#include "slashvibe_app_runtime.h"
#include "sv_app.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"
#include "lvgl.h"
#include <string.h>

#include "sv_sound_feedback.h"
#include "slashvibe_board_boot.h"
#include "slashvibe_boot_services.h"
#include "slashvibe_boot_timeline.h"
#include "slashvibe_boot_health.h"
#include "slashvibe_boot_health_policy.h"
#include "ui/display_start.h"
#include "sv_streaming.h"
#include "ui/runtime_bindings.h"
#include "usb_device_diag.h"
#include "usb_ota_session_runtime.h"

static const char *TAG = "app_runtime";

#define SV_APP_OTA_WAIT_POLL_MS 20U

/* Streaming takes the panel: held input ends and the application hears of it. */
static void stream_takes_panel(void)
{
    if(sv_selected_app.cancel_input) sv_selected_app.cancel_input();
    if(sv_selected_app.stream_started) sv_selected_app.stream_started();
}

static esp_err_t app_runtime_wait_for_boot_health(void)
{
    sv_boot_health_status_t health;
    sv_boot_health_get_status(&health);
    if(!health.pending_verify && !health.monitor_started) return ESP_OK;
    usb_device_diag_set_stage("MAIN: waiting for OTA boot health");
    for(uint32_t waited = 0U; waited <= SV_BOOT_HEALTH_DEADLINE_MS;
        waited += SV_APP_OTA_WAIT_POLL_MS) {
        sv_boot_health_get_status(&health);
        if(health.initialized && !health.pending_verify && health.running_state != NULL &&
           strcmp(health.running_state, "valid") == 0) return ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(SV_APP_OTA_WAIT_POLL_MS));
    }
    return ESP_ERR_TIMEOUT;
}

static bool app_runtime_wait_for_ota(void)
{
    usb_ota_session_runtime_status_t status;
    usb_ota_session_runtime_get_status(&status);
    if(status.active) {
        usb_device_diag_set_stage("MAIN: OTA active; normal UI deferred");
    }

    while(status.active) {
        vTaskDelay(pdMS_TO_TICKS(SV_APP_OTA_WAIT_POLL_MS));
        usb_ota_session_runtime_get_status(&status);
    }
    return status.finished;
}

esp_err_t sv_app_runtime_start(void)
{
    sv_boot_timeline_mark("display_start");
    sv_board_boot_run_startup_diagnostics();
    sv_board_boot_prepare_main_lcd_for_runtime();

    lv_display_t *big_disp = sv_main_display_runtime_start();

    if(app_runtime_wait_for_ota()) {
        usb_device_diag_set_stage("MAIN: OTA complete; awaiting restart");
        return ESP_OK;
    }
    /* The public startup/OTA interface has been established; the device service does not depend on whether the application page is successfully created.
     * Even if the display is not available, try to activate the public services and retain the existing maintenance channels. */
    ESP_RETURN_ON_ERROR(sv_boot_services_start(), TAG, "start common services failed");

    if(sv_selected_app.init_business != NULL) {
        ESP_RETURN_ON_ERROR(sv_selected_app.init_business(), TAG, "initialize selected application");
    }
    if(big_disp == NULL) {
        sv_boot_timeline_mark("display_unavailable");
        usb_device_diag_set_stage("MAIN: display unavailable; USB maintenance active");
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(sv_ui_platform_start(big_disp), TAG, "start UI runtime failed");
    sv_boot_timeline_mark("ui_ready");
    /* The UI has been initialized under a mask; the health access control is retained, and the startup beep will only be emitted after confirmation. */
    ESP_RETURN_ON_ERROR(app_runtime_wait_for_boot_health(), TAG,
                        "OTA boot health did not confirm");

    if(strcmp(SV_SELECTED_APP_NAME, "dashboard") == 0) {
        esp_err_t streaming = sv_streaming_start(big_disp, stream_takes_panel);
        if(streaming == ESP_OK) {
            sv_boot_timeline_mark("streaming_bound");
        } else {
            sv_boot_timeline_mark("streaming_unavailable");
            ESP_LOGW(TAG, "Streaming unavailable: %s", esp_err_to_name(streaming));
        }
    }

    /* Screen creation and refresh retain display locks and may inherit high priority from LVGL; they are activated only after the lock is released.
     * Audio effects should be avoided to prevent interference with real-time I2S data. Common device services should still be initiated before application startup. */
    if(board_audio_diag_enabled() && board_audio_diag_startup_enabled() &&
       !board_audio_diag_play_async(BOARD_AUDIO_DIAG_BOOT)) {
        ESP_LOGW(TAG, "startup sound was not queued");
    }

    return ESP_OK;
}
