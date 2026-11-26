#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"
#include "sv_input.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*create_page)(lv_obj_t *screen);
    bool (*handle_input)(const sv_input_sample_t *sample);
    void (*set_overlay_allowed)(bool allowed);
    void (*pause_page)(void);
    bool (*process_debug)(void);
    void (*update_page)(bool fade_active, bool overlay_allowed);
} sv_ui_application_t;
typedef struct { bool fade_active, image_visible, ota_active; } sv_ui_activity_t;
typedef struct {
    void (*read_activity)(sv_ui_activity_t *activity);
    void (*prepare_rendering)(lv_display_t *display);
    void (*page_created)(lv_obj_t *screen, lv_display_t *display);
    esp_err_t (*start_display_policy)(lv_display_t *display);
    void (*timers_created)(void);
    void (*notify_started)(void);
    void (*set_stage)(const char *stage);
    void (*write_formatted)(const char *format, ...);
    uint32_t ui_period_ms;
    void (*extra_tick)(lv_timer_t *timer);
    uint32_t extra_period_ms;
    const char *started_message;
} sv_ui_runtime_platform_t;
/* The startup layer's serial binding is enabled and copied; callbacks and text are valid during runtime. Different entrances do not allow binding changes.
 * Page/input/update callbacks belong to the LVGL owner; the business initialization is still determined by the application startup layer. */
esp_err_t sv_ui_runtime_configure(const sv_ui_application_t *application,
                                 const sv_ui_runtime_platform_t *platform);
void sv_ui_runtime_read_activity(sv_ui_activity_t *activity);
esp_err_t sv_ui_runtime_start(lv_display_t *display);
const char *sv_ui_runtime_started_log_text(void);
#ifdef __cplusplus
}
#endif
