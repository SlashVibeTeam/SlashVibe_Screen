#include "slashvibe_dashboard_app.h"

#include <stdbool.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#if defined(ESP_PLATFORM)
#include "esp_timer.h"
#endif
#include "lvgl.h"

#include "large_dashboard.h"
#include "slashvibe_dashboard_host_provider.h"
#include "slashvibe_hostlink.h"
#include "slashvibe_hostlink_state.h"

static const char *TAG = "dashboard_app";
enum {
    HOST_SYNC_INTERVAL_MS = 250U,
};

static sv_dashboard_host_provider_t *s_host_provider;
static uint32_t s_last_host_sync_ms;
static slashvibe_snapshot_mode_t s_last_snapshot_mode = SLASHVIBE_SNAPSHOT_MODE_UNKNOWN;
static bool s_create_attempted;

static uint64_t dashboard_app_now_us(void)
{
#if defined(ESP_PLATFORM)
    return (uint64_t)esp_timer_get_time();
#else
    return (uint64_t)lv_tick_get() * 1000U;
#endif
}

static large_dashboard_focus_window_result_t dashboard_app_request_focus_window(
    uint64_t current_task_id,
    int8_t direction,
    uint64_t *out_target_task_id,
    void *user_ctx)
{
    (void)user_ctx;
    slashvibe_hostlink_focus_shift_result_t result =
        slashvibe_hostlink_shift_projection_focus(
        current_task_id, direction, out_target_task_id);
    if(result == SLASHVIBE_HOSTLINK_FOCUS_SHIFT_SHIFTED) {
        s_last_host_sync_ms = 0U;
        return LARGE_DASHBOARD_FOCUS_WINDOW_SHIFTED;
    }
    return result == SLASHVIBE_HOSTLINK_FOCUS_SHIFT_GLOBAL_BOUNDARY ?
           LARGE_DASHBOARD_FOCUS_WINDOW_GLOBAL_BOUNDARY :
           LARGE_DASHBOARD_FOCUS_WINDOW_UNAVAILABLE;
}

static void *dashboard_app_calloc(size_t size)
{
    void *memory = heap_caps_calloc(1U, size,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return memory;
}

static bool dashboard_app_request_focus_target(
    uint64_t task_id, const sv_task_read_state_t *reading, const sv_app_workspace_t **out_workspace, void *user_ctx)
{
    (void)user_ctx;
    if(out_workspace != NULL) *out_workspace = NULL;
    if(s_host_provider == NULL || out_workspace == NULL ||
       !slashvibe_hostlink_select_projection_focus(task_id, reading,
            sv_dashboard_host_provider_capture, s_host_provider)) return false;
    (void)sv_dashboard_host_provider_apply_capture(s_host_provider, out_workspace);
    if(*out_workspace == NULL) *out_workspace = &s_host_provider->sync.workspace;
    s_last_host_sync_ms = lv_tick_get();
    return true;
}

static void dashboard_app_release_host_provider(void)
{
    if(s_host_provider == NULL) return;
    sv_dashboard_host_provider_deinit(s_host_provider);
    heap_caps_free(s_host_provider);
    s_host_provider = NULL;
}

static void dashboard_app_apply_workspace(const sv_app_workspace_t *workspace)
{
    if(workspace != NULL) {
        large_dashboard_set_workspace(workspace);
    }
}

static void dashboard_app_apply_snapshot_mode(slashvibe_snapshot_mode_t mode)
{
    if(mode == s_last_snapshot_mode) return;

    slashvibe_snapshot_mode_t previous_mode = s_last_snapshot_mode;
    s_last_snapshot_mode = mode;
    switch(mode) {
    case SLASHVIBE_SNAPSHOT_MODE_TOKEN_AUDIT:
        large_dashboard_set_page(LARGE_DASHBOARD_PAGE_TOKEN);
        break;
    case SLASHVIBE_SNAPSHOT_MODE_AUDIO_WAVEFORM:
    case SLASHVIBE_SNAPSHOT_MODE_BOOTING:
    case SLASHVIBE_SNAPSHOT_MODE_ERROR:
    case SLASHVIBE_SNAPSHOT_MODE_FAULT:
    case SLASHVIBE_SNAPSHOT_MODE_RECOVERY:
        large_dashboard_set_page(LARGE_DASHBOARD_PAGE_DETAIL);
        break;
    case SLASHVIBE_SNAPSHOT_MODE_TASK_BOARD:
        large_dashboard_set_page(previous_mode == SLASHVIBE_SNAPSHOT_MODE_AUDIO_WAVEFORM ?
                                 LARGE_DASHBOARD_PAGE_DETAIL :
                                 LARGE_DASHBOARD_PAGE_LIST);
        break;
    case SLASHVIBE_SNAPSHOT_MODE_BLANK:
    case SLASHVIBE_SNAPSHOT_MODE_UNKNOWN:
    default:
        break;
    }
}

bool sv_dashboard_app_create(lv_obj_t *screen)
{
    if(s_create_attempted) {
        ESP_LOGE(TAG, "Dashboard create called more than once");
        return false;
    }
    s_create_attempted = true;
    (void)TAG;

    const sv_app_workspace_t *workspace = NULL;
    if(s_host_provider == NULL) {
        s_host_provider = dashboard_app_calloc(sizeof(*s_host_provider));
    }
    if(s_host_provider == NULL ||
       !sv_dashboard_host_provider_init(s_host_provider, &workspace)) {
        ESP_LOGE(TAG, "Dashboard Host provider allocation failed");
        dashboard_app_release_host_provider();
        return false;
    }

    if(!large_dashboard_create(screen)) {
        ESP_LOGE(TAG, "Dashboard renderer initialization failed");
        dashboard_app_release_host_provider();
        return false;
    }
    large_dashboard_set_focus_window_request(
        dashboard_app_request_focus_window, NULL);
    large_dashboard_set_focus_target_request(dashboard_app_request_focus_target, NULL);
    s_last_host_sync_ms = 0;
    s_last_snapshot_mode = SLASHVIBE_SNAPSHOT_MODE_UNKNOWN;
    dashboard_app_apply_workspace(workspace);
    return true;
}

typedef struct {
    bool refresh_due;
    bool captured;
} dashboard_app_capture_t;

static void dashboard_app_capture_host_cards(
    slashvibe_hostlink_status_t status,
    const slashvibe_cards_state_t *cards,
    void *user_ctx)
{
    dashboard_app_capture_t *capture = user_ctx;
    const slashvibe_voice_overlay_state_t *previous =
        &s_host_provider->cards.voice_overlay;
    const bool present = status != SLASHVIBE_HOSTLINK_DISCONNECTED &&
                         cards != NULL && cards->voice_overlay.present;
    const bool voice_changed = present != previous->present ||
        (present && cards->voice_overlay.phase != previous->phase);
    /* Probe only the Voice header on each UI tick. Copy/project the full
     * snapshot on a phase edge or the regular content refresh, keeping Voice
     * and workspace from the same committed snapshot. No LVGL calls here. */
    if(!capture->refresh_due && !voice_changed) return;
    sv_dashboard_host_provider_capture(status, cards, s_host_provider);
    capture->captured = true;
}

static bool dashboard_app_sync_host_cards(bool force)
{
    uint32_t now_ms = lv_tick_get();
    if(s_host_provider == NULL) {
        return false;
    }
    dashboard_app_capture_t capture = {
        .refresh_due = force || s_last_host_sync_ms == 0U ||
            (uint32_t)(now_ms - s_last_host_sync_ms) >= HOST_SYNC_INTERVAL_MS,
    };
    const uint64_t capture_started_us = dashboard_app_now_us();
    if(!slashvibe_hostlink_try_read_cards(dashboard_app_capture_host_cards,
                                          &capture) || !capture.captured) {
        return false;
    }
    /* A busy reader must retry next tick, without starting a 250 ms cooldown. */
    s_last_host_sync_ms = now_ms;
    const uint64_t capture_finished_us = dashboard_app_now_us();

    const sv_app_workspace_t *workspace = NULL;
    const uint64_t apply_started_us = capture_finished_us;
    if(sv_dashboard_host_provider_apply_capture(s_host_provider, &workspace)) {
        ESP_LOGD(TAG, "Dashboard workspace updated from host provider");
        dashboard_app_apply_workspace(workspace);
        dashboard_app_apply_snapshot_mode(s_host_provider->cards.mode);
    } else if(s_host_provider->captured_status == SLASHVIBE_HOSTLINK_HAS_CARD) {
        (void)large_dashboard_rebind_snapshot_sequence(
            s_host_provider->cards.snapshot_sequence);
    }
    const uint64_t apply_finished_us = dashboard_app_now_us();
    slashvibe_hostlink_note_ui_pipeline(
        (uint32_t)(capture_finished_us - capture_started_us),
        (uint32_t)(apply_finished_us - apply_started_us));
    return true;
}

void sv_dashboard_app_sync_host_cards(void)
{
    (void)dashboard_app_sync_host_cards(false);
}

bool sv_dashboard_app_reconcile_host_cards(void)
{
    return dashboard_app_sync_host_cards(true);
}

void sv_dashboard_app_tick(uint32_t now_ms)
{
    large_dashboard_tick(now_ms);
}
