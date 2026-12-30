#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_dashboard_lvgl_plugin_switcher.h"
#include "slashvibe_plugin_switcher.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Plugin switcher flow: the switcher's rules on top of its model and view.
 *
 * KEY4 opens the row on the page that is showing, then the overview, then
 * closes back to the page. KEY3 closes back to it from either view and KEY2
 * enters the focused card. Agent Monitor returns to the session list. A
 * plugin keeps the switcher on screen until the host streams the plugin, at
 * most SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_STREAM_WAIT_MS; a plugin that cannot
 * start shows its Can't start page. Each step is reported to the host as a
 * plugin-switcher-v1 event. The flow never starts or stops streaming itself.
 * UI task only. */

#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_STREAM_WAIT_MS 1500U

typedef struct {
    /* Report a plugin-switcher-v1 event. */
    void (*send_event)(sv_plugin_switcher_event_t event, uint32_t catalog_revision,
                       uint32_t id, void *context);
    /* KEY2 on Agent Monitor: show the session list. */
    void (*show_session_list)(void *context);
    void *context;
} sv_dashboard_lvgl_plugin_switcher_flow_ops_t;

typedef struct {
    sv_plugin_switcher_t model;
    sv_dashboard_lvgl_plugin_switcher_t view;
    sv_dashboard_lvgl_plugin_switcher_flow_ops_t ops;
    bool catalog_valid;
    uint32_t catalog_revision;
    /* Source the host reports on screen, from the catalog. */
    uint32_t shown_id;
    /* Plugin whose Can't start page is up, or 0. */
    uint32_t page_id;
    /* Plugin being selected or restored while waiting for its stream, or 0. */
    uint32_t waiting_id;
    uint32_t stream_deadline_ms;
} sv_dashboard_lvgl_plugin_switcher_flow_t;

bool sv_dashboard_lvgl_plugin_switcher_flow_create(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_plugin_switcher_config_t *config,
    const sv_dashboard_lvgl_plugin_switcher_flow_ops_t *ops);
/* Apply the host catalog for the bound session. valid=false (no catalog,
 * disconnect) closes everything. HostLink acknowledges catalogs itself. When the plugin on a page or being waited for leaves, Agent Monitor shows. */
void sv_dashboard_lvgl_plugin_switcher_flow_set_catalog(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    bool valid,
    uint32_t revision,
    uint32_t shown_id,
    const sv_plugin_switcher_item_t *plugins,
    size_t count,
    uint32_t now_ms);
/* True when the bound host supports the switcher. */
bool sv_dashboard_lvgl_plugin_switcher_flow_available(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow);
/* True while the row or the overview takes the joystick and keys. */
bool sv_dashboard_lvgl_plugin_switcher_flow_is_open(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow);
/* True while the flow covers the Dashboard: open, holding or on a page. */
bool sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow);
/* KEY4 opens on the streamed or pending plugin, the Can't start page, or
 * Agent Monitor. */
uint32_t sv_dashboard_lvgl_plugin_switcher_flow_current_page(
    const sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    bool streaming);
/* KEY4 outside the switcher. Returns false when unavailable. */
bool sv_dashboard_lvgl_plugin_switcher_flow_open(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    uint32_t origin_id,
    uint32_t now_ms);
/* Input while open. Returns true when consumed, which is always while open. */
bool sv_dashboard_lvgl_plugin_switcher_flow_handle(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    sv_plugin_switcher_input_t input,
    uint32_t now_ms);
/* Route a key over Dashboard, a plugin page, a pending stream or a live stream.
 * The caller owns the transport and exits a live stream after opening the row. */
bool sv_dashboard_lvgl_plugin_switcher_flow_route(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    sv_plugin_switcher_input_t input,
    bool streaming,
    uint32_t now_ms);
/* Streaming took the screen: drop the hold, the page and any open switcher
 * without events. */
void sv_dashboard_lvgl_plugin_switcher_flow_stream_started(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow);
/* Advance motion and the stream wait. Returns true while drawing changes. */
bool sv_dashboard_lvgl_plugin_switcher_flow_tick(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    uint32_t now_ms);
void sv_dashboard_lvgl_plugin_switcher_flow_set_status(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    const sv_dashboard_lvgl_plugin_switcher_status_t *status);
void sv_dashboard_lvgl_plugin_switcher_flow_refresh_faces(
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow,
    sv_dashboard_lvgl_plugin_switcher_face_source_t source,
    void *context);

#ifdef __cplusplus
}
#endif
