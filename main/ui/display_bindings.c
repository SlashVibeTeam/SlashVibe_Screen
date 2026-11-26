#include "display_bindings.h"
#include "slashvibe_host_display_runtime.h"
#include "display_lifecycle.h"
#include "fade_bench.h"
#include "sv_streaming.h"
#include "sv_app.h"
#include "slashvibe_action_input_port.h"
#include "slashvibe_hostlink.h"
#include "usb_debug_image_runtime.h"
#include "usb_ota_session_runtime.h"

static bool read_request(void *context, sv_ui_display_request_t *out)
{
    (void)context;
    slashvibe_host_display_state_snapshot_t snapshot = {0};
    const bool known = slashvibe_hostlink_get_host_display_state(&snapshot);
    *out = (sv_ui_display_request_t){
        .asleep = known && snapshot.state == SLASHVIBE_HOST_DISPLAY_ASLEEP,
        .source_id = snapshot.session_id,
        .source_generation = snapshot.session_generation,
        .changed_ms = snapshot.changed_ms,
    };
    return known;
}

static bool owner_busy(void *context)
{
    (void)context;
    const display_lifecycle_phase_t phase = display_lifecycle_phase();
    return phase == DISPLAY_LIFECYCLE_PHASE_BOOT ||
           phase == DISPLAY_LIFECYCLE_PHASE_OTA_RECEIVING ||
           phase == DISPLAY_LIFECYCLE_PHASE_OTA_FLASHING ||
           phase == DISPLAY_LIFECYCLE_PHASE_OTA_VERIFYING ||
           usb_ota_session_runtime_is_active() || usb_debug_image_runtime_is_visible() ||
           sv_streaming_is_active() || fade_bench_running() || (sv_selected_app.debug_pending && sv_selected_app.debug_pending());
}

static void set_input_barrier(void *context, bool asleep, uint32_t changed_ms)
{
    (void)context;
    slashvibe_action_input_port_set_host_display_barrier(asleep, changed_ms);
}

static bool refresh_before_wake(void *context)
{
    (void)context;
    return !sv_selected_app.refresh_before_wake || sv_selected_app.refresh_before_wake();
}

static void cancel_input(void *context)
{
    (void)context;
    if(sv_selected_app.cancel_input) sv_selected_app.cancel_input();
}

esp_err_t sv_display_platform_start(lv_display_t *display)
{
    const sv_ui_display_ops_t ops = {
        .read_request = read_request,
        .owner_busy = owner_busy,
        .set_input_barrier = set_input_barrier,
        .refresh_before_wake = refresh_before_wake,
        .cancel_input = cancel_input,
    };
    return sv_host_display_runtime_start(display, &ops);
}
