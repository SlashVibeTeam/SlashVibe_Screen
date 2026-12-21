#include "slashvibe_plugin_switcher_runtime.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "large_dashboard.h"
#include "slashvibe_dashboard_lvgl_plugin_switcher_flow.h"
#include "slashvibe_hostlink_plugins.h"
#include "slashvibe_ui_fonts.h"
#include "slashvibe_ui_theme.h"
#include "sv_mic/sv_mic_power.h"

#include <string.h>

#define STATUS_PERIOD_MS 500U
#define FACE_PERIOD_MS 250U
#define FACE_ALIGNMENT 64U

static const char *TAG = "plugin_switcher";
static sv_dashboard_lvgl_plugin_switcher_flow_t s_flow;
static bool s_ready;
static bool s_catalog_valid;
static uint32_t s_catalog_revision;
static uint32_t s_status_ms;
static uint32_t s_faces_ms;
static bool s_animating;
/* Joystick direction held since its edge; repeats while held are refreshes. */
static slashvibe_action_input_t s_held_direction = SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP;
/* Scratch for one catalog read; too large for the UI task stack. */
static slashvibe_hostlink_plugin_catalog_t s_catalog;
static sv_plugin_switcher_item_t s_items[SV_PLUGIN_SWITCHER_PLUGIN_MAX];

static void *alloc_pixels(size_t size)
{
    return heap_caps_aligned_alloc(FACE_ALIGNMENT, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void free_pixels(void *pixels)
{
    heap_caps_free(pixels);
}

static void send_event(sv_plugin_switcher_event_t event, uint32_t catalog_revision, uint32_t id,
                       void *context)
{
    (void)context;
    if(!slashvibe_hostlink_plugin_switcher_event((uint8_t)event, catalog_revision, id)) {
        ESP_LOGW(TAG, "Switcher event %u for %u not queued", (unsigned)event, (unsigned)id);
    }
}

static void show_session_list(void *context)
{
    (void)context;
    if(large_dashboard_get_page() != LARGE_DASHBOARD_PAGE_LIST) {
        large_dashboard_set_page(LARGE_DASHBOARD_PAGE_LIST);
    }
}

static bool face_source(uint32_t id, uint32_t *inout_serial, uint8_t *dst, size_t stride,
                        void *context)
{
    (void)context;
    return slashvibe_hostlink_plugin_thumbnail_copy(id, inout_serial, dst, stride);
}

/* Applies a changed host catalog to the flow. */
static void sync_catalog(uint32_t now_ms)
{
    const bool valid = slashvibe_hostlink_plugin_catalog_read(&s_catalog);
    if(valid == s_catalog_valid && (!valid || s_catalog.revision == s_catalog_revision)) return;
    s_catalog_valid = valid;
    s_catalog_revision = valid ? s_catalog.revision : 0U;
    const size_t count = valid ? s_catalog.count : 0U;
    memset(s_items, 0, sizeof(s_items));
    for(size_t i = 0U; i < count; ++i) {
        s_items[i].id = s_catalog.plugins[i].id;
        s_items[i].cannot_start =
            (s_catalog.plugins[i].flags & SLASHVIBE_HOSTLINK_PLUGIN_FLAG_CANNOT_START) != 0U;
        memcpy(s_items[i].name, s_catalog.plugins[i].name, sizeof(s_items[i].name));
    }
    sv_dashboard_lvgl_plugin_switcher_flow_set_catalog(&s_flow, valid, s_catalog_revision,
                                                       valid ? s_catalog.shown_id : 0U,
                                                       s_items, count, now_ms);
}

static void sync_status(uint32_t now_ms, bool force)
{
    if(!force && (uint32_t)(now_ms - s_status_ms) < STATUS_PERIOD_MS) return;
    s_status_ms = now_ms;
    sv_dashboard_lvgl_plugin_switcher_status_t status = {0};
    const sv_app_workspace_t *workspace = NULL;
    uint64_t focus_task_id = 0U;
    if(large_dashboard_get_workspace(&workspace, &focus_task_id)) {
        sv_dashboard_lvgl_plugin_switcher_describe_workspace(workspace, &status);
    }
    sv_mic_tx_battery_t battery;
    if(sv_mic_tx_battery_read(&battery) == ESP_OK && battery.valid && battery.percent <= 100U) {
        status.battery_valid = true;
        status.battery_percent = battery.percent;
    }
    if(s_catalog_valid && s_catalog.clock_minutes != SLASHVIBE_HOSTLINK_PLUGIN_CLOCK_UNKNOWN) {
        status.clock_valid = true;
        status.clock_minutes = s_catalog.clock_minutes;
    }
    sv_dashboard_lvgl_plugin_switcher_flow_set_status(&s_flow, &status);
}

static void sync_faces(uint32_t now_ms, bool force)
{
    if(!force && (uint32_t)(now_ms - s_faces_ms) < FACE_PERIOD_MS) return;
    s_faces_ms = now_ms;
    sv_dashboard_lvgl_plugin_switcher_flow_refresh_faces(&s_flow, face_source, NULL);
}

bool sv_plugin_switcher_runtime_create(lv_obj_t *parent)
{
    /* Plugin names may be Chinese: the same CJK fallback as the session list. */
    const sv_dashboard_lvgl_plugin_switcher_config_t config = {
        .bar = &space_grotesk_400_24,
        .bar_strong = &space_grotesk_500_24,
        .label = sv_ui_font_with_cjk_fallback(&space_grotesk_400_24),
        .label_focus = sv_ui_font_with_cjk_fallback(&space_grotesk_700_24),
        .grid_label = sv_ui_font_with_cjk_fallback(&space_grotesk_400_18),
        .grid_label_focus = sv_ui_font_with_cjk_fallback(&space_grotesk_700_18),
        .face_name = sv_ui_font_with_cjk_fallback(&space_grotesk_700_24),
        .page_title = sv_ui_font_with_cjk_fallback(&space_grotesk_700_44),
        .page_caption = &space_grotesk_400_24,
        .reduced_motion = false,
        .alloc_pixels = alloc_pixels,
        .free_pixels = free_pixels,
    };
    const sv_dashboard_lvgl_plugin_switcher_flow_ops_t ops = {
        .send_event = send_event,
        .show_session_list = show_session_list,
    };
    s_ready = sv_dashboard_lvgl_plugin_switcher_flow_create(&s_flow, parent, &config, &ops);
    if(!s_ready) {
        ESP_LOGE(TAG, "Plugin switcher overlay unavailable");
        sv_dashboard_lvgl_plugin_switcher_destroy(&s_flow.view);
    }
    return s_ready;
}

bool sv_plugin_switcher_runtime_available(uint32_t now_ms)
{
    if(!s_ready) return false;
    sync_catalog(now_ms);
    return sv_dashboard_lvgl_plugin_switcher_flow_available(&s_flow);
}

static bool switcher_input(slashvibe_action_input_t input, sv_plugin_switcher_input_t *out)
{
    switch(input) {
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT: *out = SV_PLUGIN_SWITCHER_INPUT_LEFT; return true;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT: *out = SV_PLUGIN_SWITCHER_INPUT_RIGHT; return true;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_UP: *out = SV_PLUGIN_SWITCHER_INPUT_UP; return true;
    case SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN: *out = SV_PLUGIN_SWITCHER_INPUT_DOWN; return true;
    case SLASHVIBE_ACTION_INPUT_KEY2_DOWN: *out = SV_PLUGIN_SWITCHER_INPUT_KEY2; return true;
    case SLASHVIBE_ACTION_INPUT_KEY3_DOWN: *out = SV_PLUGIN_SWITCHER_INPUT_KEY3; return true;
    case SLASHVIBE_ACTION_INPUT_KEY4_DOWN: *out = SV_PLUGIN_SWITCHER_INPUT_KEY4; return true;
    default: return false;
    }
}

static bool is_direction(slashvibe_action_input_t input)
{
    return input >= SLASHVIBE_ACTION_INPUT_NAVIGATE_LEFT &&
           input <= SLASHVIBE_ACTION_INPUT_NAVIGATE_DOWN;
}

bool sv_plugin_switcher_runtime_handle_input(slashvibe_action_input_t input, uint32_t now_ms)
{
    if(!s_ready) return false;
    const bool repeat = is_direction(input) && input == s_held_direction;
    if(is_direction(input) || input == SLASHVIBE_ACTION_INPUT_NAVIGATE_STOP) {
        s_held_direction = input;
    }
    if(sv_dashboard_lvgl_plugin_switcher_flow_is_open(&s_flow)) {
        sv_plugin_switcher_input_t mapped;
        /* The joystick only picks, one card per push: centre, Enter and the
         * repeats of a held direction are swallowed. */
        if(repeat || !switcher_input(input, &mapped)) return true;
        return sv_dashboard_lvgl_plugin_switcher_flow_handle(&s_flow, mapped, now_ms);
    }
    if(!sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(&s_flow)) return false;
    /* Holding for a stream or on a Can't start page: only KEY4 acts. */
    if(input == SLASHVIBE_ACTION_INPUT_KEY4_DOWN) (void)sv_plugin_switcher_runtime_open(now_ms);
    return true;
}

static bool open_on(uint32_t origin_id, uint32_t now_ms)
{
    if(!sv_dashboard_lvgl_plugin_switcher_flow_open(&s_flow, origin_id, now_ms)) return false;
    sync_status(now_ms, true);
    sync_faces(now_ms, true);
    return true;
}

bool sv_plugin_switcher_runtime_open(uint32_t now_ms)
{
    if(!sv_plugin_switcher_runtime_available(now_ms)) return false;
    return open_on(sv_dashboard_lvgl_plugin_switcher_flow_current_page(&s_flow, false), now_ms);
}

bool sv_plugin_switcher_runtime_open_over_stream(uint32_t now_ms,
                                                 esp_err_t (*leave_stream)(void))
{
    if(leave_stream == NULL || !sv_plugin_switcher_runtime_available(now_ms)) return false;
    /* Draw the row first so leaving the stream presents it, not the list. */
    if(!open_on(sv_dashboard_lvgl_plugin_switcher_flow_current_page(&s_flow, true), now_ms)) {
        return false;
    }
    const esp_err_t left = leave_stream();
    if(left != ESP_OK) {
        ESP_LOGW(TAG, "Could not leave the stream: %s", esp_err_to_name(left));
        (void)sv_dashboard_lvgl_plugin_switcher_flow_handle(&s_flow, SV_PLUGIN_SWITCHER_INPUT_KEY3,
                                                            now_ms);
    }
    return true;
}

void sv_plugin_switcher_runtime_stream_started(void)
{
    if(s_ready) sv_dashboard_lvgl_plugin_switcher_flow_stream_started(&s_flow);
}

void sv_plugin_switcher_runtime_tick(uint32_t now_ms)
{
    if(!s_ready) return;
    sync_catalog(now_ms);
    if(sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(&s_flow)) {
        sync_status(now_ms, false);
        sync_faces(now_ms, false);
    }
    s_animating = sv_dashboard_lvgl_plugin_switcher_flow_tick(&s_flow, now_ms);
}

bool sv_plugin_switcher_runtime_is_animating(void)
{
    return s_animating;
}
