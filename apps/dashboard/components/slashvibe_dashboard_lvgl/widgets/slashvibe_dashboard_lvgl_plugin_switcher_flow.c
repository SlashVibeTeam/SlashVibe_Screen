#include "slashvibe_dashboard_lvgl_plugin_switcher_flow.h"

#include <string.h>

static void send(sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
                 sv_plugin_switcher_event_t event, uint32_t id)
{
    if(flow->ops.send_event != NULL) {
        flow->ops.send_event(event, flow->catalog_revision, id, flow->ops.context);
    }
}

static void hide_all(sv_dashboard_lvgl_plugin_switcher_flow_t *flow)
{
    sv_plugin_switcher_close(&flow->model);
    sv_dashboard_lvgl_plugin_switcher_hide(&flow->view);
    flow->page_id = SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
    flow->waiting_id = 0U;
}

bool sv_dashboard_lvgl_plugin_switcher_flow_create(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_plugin_switcher_config_t *config,
    const sv_dashboard_lvgl_plugin_switcher_flow_ops_t *ops)
{
    if(flow == NULL) return false;
    memset(flow, 0, sizeof(*flow));
    if(ops != NULL) flow->ops = *ops;
    sv_plugin_switcher_init(&flow->model);
    return sv_dashboard_lvgl_plugin_switcher_create(&flow->view, parent, config);
}

void sv_dashboard_lvgl_plugin_switcher_flow_set_catalog(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    bool valid,
    uint32_t revision,
    uint32_t shown_id,
    const sv_plugin_switcher_item_t *plugins,
    size_t count,
    uint32_t now_ms)
{
    if(flow == NULL) return;
    if(!valid) {
        if(flow->catalog_valid || sv_dashboard_lvgl_plugin_switcher_is_visible(&flow->view)) {
            hide_all(flow);
        }
        flow->catalog_valid = false;
        flow->catalog_revision = 0U;
        flow->shown_id = SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
        (void)sv_plugin_switcher_set_plugins(&flow->model, NULL, 0U);
        /* A new host can reuse every plugin ID and thumbnail serial. */
        for(size_t i = 1U; i < SV_PLUGIN_SWITCHER_ITEM_MAX; ++i) {
            flow->view.cards[i].id = 0U;
            flow->view.cards[i].serial = 0U;
            flow->view.cards[i].name_face = false;
        }
        return;
    }
    flow->catalog_valid = true;
    flow->catalog_revision = revision;
    flow->shown_id = shown_id;
    if(sv_plugin_switcher_set_plugins(&flow->model, plugins, count) &&
       sv_plugin_switcher_is_open(&flow->model)) {
        sv_dashboard_lvgl_plugin_switcher_present(&flow->view, &flow->model, now_ms);
    }
    if(flow->page_id != SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID) {
        const int index = sv_plugin_switcher_find(&flow->model, flow->page_id);
        if(index < 0 || !flow->model.items[index].cannot_start) {
            /* Gone, or now startable: the host streams it or Agent Monitor shows. */
            sv_dashboard_lvgl_plugin_switcher_hide(&flow->view);
            flow->page_id = SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
        }
    }
    if(flow->waiting_id != 0U && sv_plugin_switcher_find(&flow->model, flow->waiting_id) < 0) {
        hide_all(flow);
    }
}

bool sv_dashboard_lvgl_plugin_switcher_flow_available(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow)
{
    return flow != NULL && flow->catalog_valid;
}

bool sv_dashboard_lvgl_plugin_switcher_flow_is_open(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow)
{
    return flow != NULL && sv_plugin_switcher_is_open(&flow->model);
}

bool sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow)
{
    return flow != NULL && sv_dashboard_lvgl_plugin_switcher_is_visible(&flow->view);
}

uint32_t sv_dashboard_lvgl_plugin_switcher_flow_current_page(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    bool streaming)
{
    if(flow == NULL) return SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
    if(streaming) return flow->shown_id;
    return flow->waiting_id != 0U ? flow->waiting_id : flow->page_id;
}

bool sv_dashboard_lvgl_plugin_switcher_flow_open(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    uint32_t origin_id,
    uint32_t now_ms)
{
    if(!sv_dashboard_lvgl_plugin_switcher_flow_available(flow)) return false;
    if(sv_plugin_switcher_is_open(&flow->model)) return true;
    /* The model now owns the origin. Expiry of the old page must not hide the row. */
    flow->page_id = SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
    flow->waiting_id = 0U;
    sv_plugin_switcher_open(&flow->model, origin_id);
    sv_dashboard_lvgl_plugin_switcher_present(&flow->view, &flow->model, now_ms);
    send(flow, SV_PLUGIN_SWITCHER_EVENT_OPENED, flow->model.origin_id);
    return true;
}

bool sv_dashboard_lvgl_plugin_switcher_flow_route(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    sv_plugin_switcher_input_t input,
    bool streaming,
    uint32_t now_ms)
{
    if(sv_dashboard_lvgl_plugin_switcher_flow_is_open(flow)) {
        return sv_dashboard_lvgl_plugin_switcher_flow_handle(flow, input, now_ms);
    }
    if(input != SV_PLUGIN_SWITCHER_INPUT_KEY4) {
        return streaming || sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(flow);
    }
    const uint32_t origin = sv_dashboard_lvgl_plugin_switcher_flow_current_page(flow, streaming);
    return sv_dashboard_lvgl_plugin_switcher_flow_open(flow, origin, now_ms);
}

/* Keep the closed switcher on screen until the host streams id. */
static void wait_for_stream(sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
                            uint32_t id, uint32_t now_ms)
{
    sv_dashboard_lvgl_plugin_switcher_hold(&flow->view);
    flow->waiting_id = id;
    flow->stream_deadline_ms = now_ms + SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_STREAM_WAIT_MS;
}

static void show_page(sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
                      const sv_plugin_switcher_item_t *item)
{
    sv_dashboard_lvgl_plugin_switcher_show_page(&flow->view, item->name);
    flow->page_id = item->id;
}

static void enter(sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
                  const sv_plugin_switcher_item_t *item, uint32_t now_ms)
{
    const uint32_t id = item->id;
    if(id == SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID) {
        sv_dashboard_lvgl_plugin_switcher_hide(&flow->view);
        if(flow->ops.show_session_list != NULL) flow->ops.show_session_list(flow->ops.context);
    } else if(item->cannot_start) {
        show_page(flow, item);
    } else {
        wait_for_stream(flow, id, now_ms);
    }
    send(flow, SV_PLUGIN_SWITCHER_EVENT_SELECTED, id);
}

static void close_to_origin(sv_dashboard_lvgl_plugin_switcher_flow_t *flow, uint32_t now_ms)
{
    const uint32_t origin = flow->model.origin_id;
    const int index = sv_plugin_switcher_find(&flow->model, origin);
    if(origin == SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID || index < 0) {
        hide_all(flow);
    } else if(flow->model.items[index].cannot_start) {
        show_page(flow, &flow->model.items[index]);
    } else {
        wait_for_stream(flow, origin, now_ms);
    }
    send(flow, SV_PLUGIN_SWITCHER_EVENT_CLOSED,
         index < 0 ? SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID : origin);
}

bool sv_dashboard_lvgl_plugin_switcher_flow_handle(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    sv_plugin_switcher_input_t input,
    uint32_t now_ms)
{
    if(!sv_dashboard_lvgl_plugin_switcher_flow_is_open(flow)) return false;
    /* As in the prototype, input waits for the morph to finish. */
    if(sv_dashboard_lvgl_plugin_switcher_phase(&flow->view) ==
       SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH) {
        return true;
    }
    const sv_plugin_switcher_item_t focused = *sv_plugin_switcher_focused(&flow->model);
    switch(sv_plugin_switcher_handle(&flow->model, input)) {
    case SV_PLUGIN_SWITCHER_RESULT_ENTER:
        enter(flow, &focused, now_ms);
        break;
    case SV_PLUGIN_SWITCHER_RESULT_CLOSE:
        close_to_origin(flow, now_ms);
        break;
    case SV_PLUGIN_SWITCHER_RESULT_MOVED:
    case SV_PLUGIN_SWITCHER_RESULT_TO_GRID:
        sv_dashboard_lvgl_plugin_switcher_present(&flow->view, &flow->model, now_ms);
        break;
    default:
        break;
    }
    return true;
}

void sv_dashboard_lvgl_plugin_switcher_flow_stream_started(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow)
{
    if(flow == NULL) return;
    hide_all(flow);
}

bool sv_dashboard_lvgl_plugin_switcher_flow_tick(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    uint32_t now_ms)
{
    if(flow == NULL) return false;
    if(flow->waiting_id != 0U && (int32_t)(now_ms - flow->stream_deadline_ms) >= 0) {
        /* The host did not stream in time: fall back to Agent Monitor. */
        hide_all(flow);
        return true;
    }
    return sv_dashboard_lvgl_plugin_switcher_step(&flow->view, now_ms);
}

void sv_dashboard_lvgl_plugin_switcher_flow_set_status(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    const sv_dashboard_lvgl_plugin_switcher_status_t *status)
{
    if(flow != NULL && status != NULL) {
        sv_dashboard_lvgl_plugin_switcher_set_status(&flow->view, status);
    }
}

void sv_dashboard_lvgl_plugin_switcher_flow_refresh_faces(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    sv_dashboard_lvgl_plugin_switcher_face_source_t source,
    void *context)
{
    if(flow == NULL) return;
    sv_dashboard_lvgl_plugin_switcher_refresh_faces(&flow->view, source, context);
}
