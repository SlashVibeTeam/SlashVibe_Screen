#include "bsp/display_native.h"
#include "maintenance/device_bindings.h"
#include "slashvibe_boot_services.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "sv_sound_feedback.h"
#include "audio/feedback_bindings.h"
#include "bsp/board_led.h"
#include "bsp/usb_device.h"
#include "board_profile.h"
#include "slashvibe_action_input_port.h"
#include "slashvibe_boot_timeline.h"
#include "slashvibe_aw_speaker_playback.h"
#include "slashvibe_mic_control_runtime.h"
#include "slashvibe_mic_event_router.h"
#include "slashvibe_sound_assets.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "bsp/mic_tx_usb.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "usb_device_diag.h"
#include "hostlink/transport_bindings.h"
#include "usb_mic_input.h"
#include "usb_ota_session_runtime.h"
#include "ota/session_bindings.h"
#include "slashvibe_brightness_runtime.h"
#include "settings/platform.h"

#define RECOVERY_START_TASK_STACK_SIZE 4096U
#define RECOVERY_START_TASK_PRIORITY 4U
#define RECOVERY_START_TASK_CORE_ID 1
#define RECOVERY_START_DELAY_MS 1000U
#define RECOVERY_START_TIMEOUT_MS 5000U

typedef enum {
    RECOVERY_START_IDLE = 0,
    RECOVERY_START_INITIALIZING,
    RECOVERY_START_READY,
    RECOVERY_START_FAILED,
} recovery_start_state_t;

static portMUX_TYPE s_recovery_start_mux = portMUX_INITIALIZER_UNLOCKED;
static StaticSemaphore_t s_recovery_start_done_storage;
static SemaphoreHandle_t s_recovery_start_done;
static recovery_start_state_t s_recovery_start_state = RECOVERY_START_IDLE;
static esp_err_t s_recovery_start_result = ESP_ERR_INVALID_STATE;
#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
static esp_err_t s_tx_usb_prepare_result = ESP_ERR_INVALID_STATE;
#endif
#if CONFIG_SLASHVIBE_AUDIO_DIAG_ENABLE
static esp_err_t s_speaker_prepare_result = ESP_ERR_INVALID_STATE;
#endif

static void boot_services_recovery_start_task(void *arg)
{
    (void)arg;
    /* Keep normal first-frame latency independent from TinyUSB installation. */
    vTaskDelay(pdMS_TO_TICKS(RECOVERY_START_DELAY_MS));
    const esp_err_t result = usb_device_transport_runtime_start_recovery();
    if(result == ESP_OK) {
        sv_boot_timeline_mark("recovery_ready");
    } else {
        ESP_LOGE("boot_services",
                 "recovery USB initialization failed: %s",
                 esp_err_to_name(result));
    }

    taskENTER_CRITICAL(&s_recovery_start_mux);
    s_recovery_start_result = result;
    s_recovery_start_state = result == ESP_OK
        ? RECOVERY_START_READY
        : RECOVERY_START_FAILED;
    taskEXIT_CRITICAL(&s_recovery_start_mux);
    xSemaphoreGive(s_recovery_start_done);
    vTaskDelete(NULL);
}

esp_err_t sv_boot_services_wait_for_recovery(void)
{
    taskENTER_CRITICAL(&s_recovery_start_mux);
    const recovery_start_state_t state = s_recovery_start_state;
    const esp_err_t result = s_recovery_start_result;
    taskEXIT_CRITICAL(&s_recovery_start_mux);

    if(state == RECOVERY_START_READY || state == RECOVERY_START_FAILED) {
        return result;
    }
    if(state != RECOVERY_START_INITIALIZING || s_recovery_start_done == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if(xSemaphoreTake(s_recovery_start_done,
                      pdMS_TO_TICKS(RECOVERY_START_TIMEOUT_MS)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    taskENTER_CRITICAL(&s_recovery_start_mux);
    const recovery_start_state_t completed_state = s_recovery_start_state;
    const esp_err_t completed_result = s_recovery_start_result;
    taskEXIT_CRITICAL(&s_recovery_start_mux);
    return completed_state == RECOVERY_START_READY ||
           completed_state == RECOVERY_START_FAILED
        ? completed_result
        : ESP_ERR_INVALID_STATE;
}

static void boot_services_bsp_diag(const char *message)
{
    usb_device_diag_set_stage(message);
}

static void boot_services_init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if(ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

static void boot_services_report_board_profile(void)
{
    usb_device_diag_local("BOOT board=%s main_lcd=%s small_lcd=%s usb=%04x:%04x usb_product=%s usb_serial=%s usb_audio=%s audio_diag=%s speaker=%s",
                               SLASHVIBE_BOARD_PROFILE_NAME,
                               SLASHVIBE_MAIN_LCD_PROFILE_NAME,
                               SLASHVIBE_SMALL_LCD_STATE,
                               SLASHVIBE_USB_VID_VALUE,
                               SLASHVIBE_USB_PID_VALUE,
                               SLASHVIBE_USB_PRODUCT_NAME,
                               bsp_usb_device_serial(),
                               SLASHVIBE_USB_AUDIO_STATE,
                               SLASHVIBE_AUDIO_DIAG_STATE,
                               SLASHVIBE_SPEAKER_BACKEND_NAME);
}

void sv_boot_services_prepare(void)
{
    ESP_ERROR_CHECK(bsp_display_set_diag_callback(boot_services_bsp_diag));
    const esp_err_t led_result = board_led_init();
    if(led_result != ESP_OK && led_result != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGE("boot_services", "board LED initialization failed: %s", esp_err_to_name(led_result));
    }
    boot_services_init_nvs();
    ESP_ERROR_CHECK(sv_sound_assets_init());
    ESP_ERROR_CHECK(sv_ota_session_platform_start());
    ESP_ERROR_CHECK(sv_device_maintenance_bindings_start());
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    /* Reserve required internal buffers before UI allocations fragment the heap. */
    (void)slashvibe_mic_control_audio_prepare();
#endif
#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
    s_tx_usb_prepare_result = slashvibe_tx_usb_runtime_prepare();
#endif
#if CONFIG_SLASHVIBE_AUDIO_DIAG_ENABLE
    s_speaker_prepare_result = board_audio_diag_prepare();
#endif
}

esp_err_t sv_boot_services_start_recovery(void)
{
    taskENTER_CRITICAL(&s_recovery_start_mux);
    const recovery_start_state_t state = s_recovery_start_state;
    const esp_err_t previous_result = s_recovery_start_result;
    if(state == RECOVERY_START_IDLE) {
        s_recovery_start_state = RECOVERY_START_INITIALIZING;
    }
    taskEXIT_CRITICAL(&s_recovery_start_mux);

    if(state == RECOVERY_START_INITIALIZING || state == RECOVERY_START_READY) {
        return ESP_OK;
    }
    if(state == RECOVERY_START_FAILED) {
        return previous_result;
    }

    s_recovery_start_done =
        xSemaphoreCreateBinaryStatic(&s_recovery_start_done_storage);
    if(s_recovery_start_done == NULL ||
       xTaskCreatePinnedToCore(boot_services_recovery_start_task,
                               "usb_recovery_start",
                               RECOVERY_START_TASK_STACK_SIZE,
                               NULL,
                               RECOVERY_START_TASK_PRIORITY,
                               NULL,
                               RECOVERY_START_TASK_CORE_ID) != pdPASS) {
        taskENTER_CRITICAL(&s_recovery_start_mux);
        s_recovery_start_result = ESP_ERR_NO_MEM;
        s_recovery_start_state = RECOVERY_START_FAILED;
        taskEXIT_CRITICAL(&s_recovery_start_mux);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void boot_services_component_result(const char *component, esp_err_t result)
{
    if(result != ESP_OK && result != ESP_ERR_NOT_SUPPORTED)
        ESP_LOGE("boot_services", "%s unavailable: %s", component, esp_err_to_name(result));
}

esp_err_t sv_boot_services_start(void)
{
    ESP_RETURN_ON_ERROR(sv_boot_services_wait_for_recovery(),
                        "boot_services",
                        "recovery USB did not become ready");
    /* The normal order remains unchanged; unavailable backends are rejected by various components, and they cannot block other services. */
    boot_services_component_result("sound feedback", sv_sound_feedback_platform_start());
    board_audio_diag_force_off();

#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
    if(s_tx_usb_prepare_result != ESP_OK) {
        boot_services_component_result("TX USB", s_tx_usb_prepare_result);
    } else {
        slashvibe_tx_usb_ota_bridge_init();
    }
#endif
    esp_err_t action_input_result = slashvibe_action_input_port_start();
    boot_services_component_result("input", action_input_result);
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    esp_err_t router_result = slashvibe_mic_event_router_start();
    esp_err_t mic_control_result = slashvibe_mic_control_runtime_start();
    boot_services_component_result("Mic router", router_result);
    boot_services_component_result("MicControl", mic_control_result);
    if(mic_control_result == ESP_OK) {
        slashvibe_mic_control_runtime_stats_t mic_stats;
        slashvibe_mic_control_runtime_get_stats(&mic_stats);
        boot_services_component_result("Mic audio", mic_stats.audio_start_result);
#if CONFIG_SLASHVIBE_MIC_AC710_COMPAT
        boot_services_component_result("pairing", slashvibe_ac710_pair_runtime_init());
#endif
    }
#endif
    /* All modes share the same settings provider, which is initialized before HostLink and the application entry. */
    if(!sv_settings_service_is_ready()) {
        ESP_RETURN_ON_ERROR(sv_settings_service_init(),
                            "boot_services", "initialize shared settings failed");
    }
    /* Recovery USB owns CDC early; expose HostLink only after providers start. */
    ESP_RETURN_ON_ERROR(usb_device_transport_runtime_enable_hostlink(),
                        "boot_services",
                        "enable HostLink failed");
    sv_boot_timeline_mark("usb_ready");
    usb_device_diag_set_stage("BOOT: usb device started");
#if CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE
    boot_services_component_result("AW playback", slashvibe_aw_speaker_playback_start());
#endif
#if CONFIG_SLASHVIBE_AUDIO_DIAG_ENABLE
    boot_services_component_result("speaker", s_speaker_prepare_result);
#endif
    boot_services_report_board_profile();
    /* The public wiring and communication are completed; whether each peripheral is available is still reported through their own status interfaces. */
    sv_boot_timeline_mark("services_ready");
    usb_device_diag_set_stage("BOOT: common services ready");
    return ESP_OK;
}
