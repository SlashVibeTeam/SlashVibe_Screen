/* Exercise the firmware adapter with real input decoding, model and LVGL view.
 * Keep its private state in this test translation unit for teardown. */
#include "plugin_switcher_sim.h"
#include "slashvibe_dashboard_input.h"
#include "sv_buttons.h"
#include "slashvibe_plugin_switcher_runtime.c"

static slashvibe_hostlink_plugin_catalog_t s_host;
static sv_joystick_mapping_t s_mapping;
static sv_sim_plugin_event_t s_event;
static unsigned s_returns;
static bool s_store_busy;

bool slashvibe_hostlink_plugin_catalog_read(slashvibe_hostlink_plugin_catalog_t *out)
{
    if(s_store_busy || s_host.session_generation == 0U) {
        return false;
    }
    *out = s_host;
    return true;
}

bool slashvibe_hostlink_plugin_session_current(uint32_t generation)
{
    return generation == s_host.session_generation;
}

bool slashvibe_hostlink_plugin_thumbnail_copy(uint32_t id, uint32_t *serial,
                                              uint8_t *dst, size_t stride)
{
    (void)id;
    (void)serial;
    (void)dst;
    (void)stride;
    return false;
}

bool slashvibe_hostlink_plugin_switcher_event(sv_plugin_switcher_event_t event,
                                              uint32_t revision, uint32_t id,
                                              uint32_t generation)
{
    if(generation != s_host.session_generation || revision != s_host.revision) {
        return false;
    }
    s_event = (sv_sim_plugin_event_t){event, id};
    return true;
}

void slashvibe_hostlink_plugin_switcher_dismiss(void)
{
    s_event = (sv_sim_plugin_event_t){0};
}

uint32_t large_dashboard_map_joystick_key(uint32_t physical_key)
{
    return sv_dashboard_input_map_key(&s_mapping, physical_key);
}

bool large_dashboard_handle_source_switch(void)
{
    ++s_returns;
    return true;
}

void large_dashboard_cancel_held_inputs(void)
{
}

large_dashboard_page_t large_dashboard_get_page(void)
{
    return LARGE_DASHBOARD_PAGE_LIST;
}

void large_dashboard_set_page(large_dashboard_page_t page)
{
    (void)page;
}

const sv_app_workspace_t *large_dashboard_get_workspace(void)
{
    return NULL;
}

esp_err_t sv_mic_tx_battery_read(sv_mic_tx_battery_t *out)
{
    (void)out;
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t leave_stream(void)
{
    return sv_dashboard_lvgl_plugin_switcher_flow_is_open(&s_flow) ?
        ESP_OK : ESP_ERR_INVALID_STATE;
}

static bool press(uint8_t key, uint32_t now_ms)
{
    const sv_input_event_t edge = {
        .kind = SV_INPUT_KIND_BUTTON, .element_id = key,
        .phase = SV_INPUT_PHASE_DOWN, .value = 1,
    };
    slashvibe_action_input_t input;
    return sv_buttons_action(&edge, &input) && sv_plugin_switcher_runtime_handle_input(input, now_ms);
}

bool sv_sim_plugin_switcher_check_runtime(lv_obj_t *parent)
{
    if(!sv_plugin_switcher_runtime_create(parent)) {
        return false;
    }
    bool ok = !press(SV_INPUT_ELEMENT_KEY4, 0U) && s_returns == 1U;
    s_host = (slashvibe_hostlink_plugin_catalog_t){
        .session_generation = 1U, .revision = 1U, .count = 3U,
        .plugins = {{.id = 10U, .name = "First"}, {.id = 20U, .name = "Second"},
                    {.id = 30U, .name = "Third"}},
    };
    s_mapping.transform = SV_JOYSTICK_TRANSFORM_ROTATE_RIGHT_90;
    ok &= press(SV_INPUT_ELEMENT_KEY4, 10U);
    ok &= sv_plugin_switcher_runtime_handle_input(SLASHVIBE_ACTION_INPUT_NAVIGATE_UP, 20U);
    ok &= press(SV_INPUT_ELEMENT_KEY2, 30U);
    ok &= s_event.event == SV_PLUGIN_SWITCHER_EVENT_SELECTED && s_event.id == 10U;

    /* Release over the stream. The next push has the same physical direction. */
    sv_plugin_switcher_runtime_stream_started();
    s_host.shown_id = 10U;
    ++s_host.revision;
    ok &= sv_plugin_switcher_runtime_open_over_stream(40U, leave_stream);
    ok &= s_event.event == SV_PLUGIN_SWITCHER_EVENT_OPENED && s_event.id == 10U;
    ok &= sv_plugin_switcher_runtime_handle_input(SLASHVIBE_ACTION_INPUT_NAVIGATE_UP, 50U);
    ok &= press(SV_INPUT_ELEMENT_KEY2, 60U);
    ok &= s_event.event == SV_PLUGIN_SWITCHER_EVENT_SELECTED && s_event.id == 20U;

    /* A rebind while streaming can skip the invalid tick and reuse the revision. */
    sv_plugin_switcher_runtime_stream_started();
    ++s_host.session_generation;
    s_host.shown_id = 30U;
    s_host.plugins[1].id = 40U;
    ok &= sv_plugin_switcher_runtime_open_over_stream(70U, leave_stream);
    ok &= s_event.event == SV_PLUGIN_SWITCHER_EVENT_OPENED && s_event.id == 30U;
    s_store_busy = true;
    sv_plugin_switcher_runtime_tick(80U);
    s_store_busy = false;
    s_mapping.transform = SV_JOYSTICK_TRANSFORM_MIRROR_HORIZONTAL;
    ok &= sv_plugin_switcher_runtime_handle_input(SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT, 90U);
    ok &= press(SV_INPUT_ELEMENT_KEY2, 100U);
    ok &= s_event.event == SV_PLUGIN_SWITCHER_EVENT_SELECTED && s_event.id == 40U;

    /* Display sleep can discard CENTER without closing the switcher. */
    ok &= press(SV_INPUT_ELEMENT_KEY4, 110U);
    ok &= sv_plugin_switcher_runtime_handle_input(SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT, 120U);
    ok &= sv_plugin_switcher_runtime_handle_input(SLASHVIBE_ACTION_INPUT_NAVIGATE_RIGHT, 500U);
    ok &= s_flow.model.focus == 0U;
    ok &= press(SV_INPUT_ELEMENT_KEY3, 510U);
    ok &= s_event.event == SV_PLUGIN_SWITCHER_EVENT_CLOSED && s_event.id == 40U;
    sv_dashboard_lvgl_plugin_switcher_destroy(&s_flow.view);
    s_ready = false;
    return ok;
}
