#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"
#include "sv_input.h"
#include "sv_hostlink_app_config.h"

typedef struct {
    /* Enable the default task receiver and its bounded storage at boot. */
    sv_hostlink_app_config_t hostlink;
    esp_err_t (*init_business)(void); /* Optional, called during normal startup. */
    /* create_page is required. UI callbacks run under the existing LVGL owner. */
    bool (*create_page)(lv_obj_t *parent);
    /* The sample is valid during this call. Copy it if background work needs it. */
    bool (*handle_input)(const sv_input_sample_t *sample);
    void (*set_overlay_allowed)(bool allowed);
    /* Optional application diagnostics; called with a normalized KEY/UI command. */
    esp_err_t (*debug_command)(const char *command);
    /* Both UI tasks and display wake-up monitoring tasks will be queried; they must be concurrent-safe and bounded, and operations on LVGL should not occur. */
    bool (*debug_pending)(void);
    bool (*process_debug)(void);
    void (*pause_page)(void);
    void (*update_page)(bool fade_active, bool overlay_allowed);
    bool (*refresh_before_wake)(void);
    void (*cancel_input)(void);
    /* Optional. Input while a host stream owns the panel; the sample is
     * already reported to the host. leave_stream hands the panel back to
     * LVGL. Returns true when the application handled the sample. */
    bool (*handle_stream_input)(const sv_input_sample_t *sample,
                                esp_err_t (*leave_stream)(void));
    /* Optional. A host stream took the panel. UI task. */
    void (*stream_started)(void);
} sv_app_t;

extern const sv_app_t sv_selected_app;
