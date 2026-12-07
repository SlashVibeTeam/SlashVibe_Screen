#include "ui/display_start.h"

#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "esp_lv_adapter_ui.h"
#include "lvgl.h"

#include "bsp/display.h"
#include "display_blend_accel.h"
#include "display_lifecycle.h"
#include "ui/lifecycle_bindings.h"
#include "sv_streaming.h"
#include "slashvibe_board_boot.h"
#include "sv_debug_boot.h"
#include "slashvibe_boot_timeline.h"
#include "slashvibe_settings_brightness.h"
#include "sv_settings.h"
#include "usb_device_diag.h"
#include "usb_device_state.h"
#include "usb_ota_session_runtime.h"

static atomic_bool s_display_ready;

static bool main_display_ota_event_cb(const usb_ota_event_t *event, void *user)
{
    (void)user;
    if(!event) {
        return false;
    }

    if(!atomic_load_explicit(&s_display_ready, memory_order_acquire)) {
        /* Retained events are replayed after show_boot().  Avoid mutating
         * lifecycle state before LVGL exists, while rejecting live admission
         * that would otherwise be overwritten by the boot frame. */
        if(event->replay) return true;
        if(event->type == USB_OTA_EVENT_BEGIN ||
           event->type == USB_OTA_EVENT_VERIFYING) {
            return false;
        }
    }

    switch(event->type) {
        case USB_OTA_EVENT_BEGIN:
            if(sv_streaming_is_active() && sv_streaming_set_mode(false) != ESP_OK) return false;
            display_lifecycle_enter_ota(event->expected_size,
                                        event->partition);
            break;
        case USB_OTA_EVENT_FLASH_BEGIN:
            display_lifecycle_begin_ota_flash();
            break;
        case USB_OTA_EVENT_PROGRESS:
            display_lifecycle_update_ota(event->written, event->expected_size);
            break;
        case USB_OTA_EVENT_VERIFYING:
            display_lifecycle_begin_ota_verification();
            break;
        case USB_OTA_EVENT_DONE:
            display_lifecycle_finish_ota(true);
            break;
        case USB_OTA_EVENT_ABORT:
            display_lifecycle_finish_ota(false);
            break;
        default:
            break;
    }
    return true;
}

static esp_err_t show_system_boot_on_ui(const void *argument)
{
    lv_display_t *display = *(lv_display_t *const *)argument;
    if(sv_display_lifecycle_configure(display) != ESP_OK || !display_lifecycle_show_boot())
        return ESP_FAIL;
    atomic_store_explicit(&s_display_ready, true, memory_order_release);
    usb_ota_session_runtime_set_event_callback(main_display_ota_event_cb, NULL);
    usb_device_state_notify_main_display_started();
    return ESP_OK;
}
static esp_err_t initialize_blend_on_ui(const void *argument)
{
    return display_blend_accel_init(*(lv_display_t *const *)argument);
}

lv_display_t *sv_main_display_runtime_start(void)
{
    atomic_store_explicit(&s_display_ready, false, memory_order_release);
    /* Register before the delayed USB startup task can accept OTA. While the
     * display is initializing, BEGIN fails closed instead of racing flash. */
    usb_ota_session_runtime_set_event_callback(main_display_ota_event_cb, NULL);
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        /* The screen installation orientation is flipped by 180°, while the 800×480 landscape logical coordinates remain unchanged. */
        .rotation = ESP_LV_ADAPTER_ROTATE_270,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL,
    };
#if CONFIG_FREERTOS_NUMBER_OF_CORES > 1
    /* Keep LVGL isolated from USB/HostLink and audio work on core 0. */
    cfg.lv_adapter_cfg.task_core_id = 1;
    cfg.lv_adapter_cfg.task_priority = 7;
    cfg.lv_adapter_cfg.task_max_delay_ms = 8;
#endif

    /* A soft reset can leave the PWM pin high until the BSP configures LEDC.
     * Blank the backlight before panel/DSI initialization so no uncommitted
     * controller color can become visible. */
    const esp_err_t blank_result =
        sv_board_boot_main_lcd_backlight_set(false);
    if(blank_result != ESP_OK) {
        usb_device_diag_local("MAIN initial backlight blank failed (%s)",
                               esp_err_to_name(blank_result));
    }
    usb_device_diag_set_stage("MAIN: calling bsp_display_start_with_config");
    lv_display_t *display = bsp_display_start_with_config(&cfg);
    usb_device_diag_local("MAIN bsp_display_start_with_config returned %p", display);
    if(!display) {
        usb_ota_session_runtime_set_event_callback(NULL, NULL);
        usb_device_diag_set_stage("MAIN: display unavailable; USB maintenance active");
        ESP_LOGE("main_display", "Main display initialization failed closed");
        return NULL;
    }
    esp_lv_adapter_ui_result_t ui_result;
    if(esp_lv_adapter_execute_ui(show_system_boot_on_ui, &display, sizeof(display), 20000U, &ui_result) != ESP_OK) {
        if(!ui_result.pending) {
            atomic_store_explicit(&s_display_ready, false, memory_order_release);
            usb_ota_session_runtime_set_event_callback(NULL, NULL);
        }
        /* The executed operations have a static display; the BEGIN gatekeeping remains intact until they are completed, and flash cannot preempt them. */
        usb_device_diag_local("MAIN display lifecycle unavailable");
        return NULL;
    }
    sv_settings_t committed_settings = sv_settings_defaults();
    const esp_err_t settings_result =
        sv_settings_load(&committed_settings);
    const uint8_t brightness_percent = committed_settings.brightness_percent;
    if(settings_result != ESP_OK) {
        usb_device_diag_local("MAIN settings unavailable (%s); brightness default=%u",
                               esp_err_to_name(settings_result),
                               (unsigned)brightness_percent);
    }
    const uint8_t initial_brightness =
        sv_board_boot_main_lcd_backlight_show_boot(brightness_percent);
    sv_boot_timeline_mark("boot_visible");
    sv_board_boot_main_lcd_backlight_fade_from(initial_brightness,
                                               brightness_percent);
    esp_err_t blend_accel_ret = esp_lv_adapter_execute_ui(initialize_blend_on_ui, &display, sizeof(display), 20000U, NULL);
    usb_device_diag_local("MAIN blend accel %s", esp_err_to_name(blend_accel_ret));
    if(sv_debug_display_bringup() != ESP_OK) return NULL;
    return display;
}
