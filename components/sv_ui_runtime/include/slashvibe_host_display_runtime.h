#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Latest display intent. Identifiers are only used to detect whether the intent/source has changed during the waiting period; they do not explain the communication protocol. */
typedef struct {
    bool asleep;
    uint64_t source_id;          /* The source session identifier is not interpreted during execution. */
    uint32_t source_generation;  /* Changes that occur due to changes in sources, even if the current intent is unknown. */
    uint32_t changed_ms;         /* The millisecond time during intention changes, using the same time base as that of input barriers. */
} sv_ui_display_request_t;

typedef struct {
    void *context;
    /* Required. UI tasks and wake-up monitoring task calls; concurrent safety, bounded, no operations on LVGL.
     * Provide the complete value of the same version each time; if the value is known, include it. If unknown, also include the source.
     * For the "generation" field, the other fields can be set to zero. */
    bool (*read_request)(void *context, sv_ui_display_request_t *out);
    /* Required. Both tasks may call this method; "Maintain/Start" will return true when displayed. */
    bool (*owner_busy)(void *context);
    /* Required. The UI task updates the input barrier before processing the page. */
    void (*set_input_barrier)(void *context, bool asleep, uint32_t changed_ms);
    /* Only for UI task calls. Returns false if refresh is not completed, keeps the screen dark, and tries again next time. */
    bool (*refresh_before_wake)(void *context);
    void (*cancel_input)(void *context);
} sv_ui_display_ops_t;

/* The initiator makes serial calls. Copy the entry table; the context must be valid during the device's operation.
 * For the same display and entry table, repeated launches are allowed; however, changing the table or display after the operation is not permitted.
 * Failure can be retried. When not started, the process/poll does nothing; the task only pauses the LVGL worker it owns. */
esp_err_t sv_host_display_runtime_start(lv_display_t *display, const sv_ui_display_ops_t *ops);
/* Only called by the LVGL worker with a display lock; true indicates that this tick pauses page processing. */
bool sv_host_display_runtime_process_ui(void);
/* This is a non-UI task call; it does not operate on the LVGL object, but only resumes the worker that was paused in this component. */
void sv_host_display_runtime_poll_wake(void);

#ifdef __cplusplus
}
#endif
