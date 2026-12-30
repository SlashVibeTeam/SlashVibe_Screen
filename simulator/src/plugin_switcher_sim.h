#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_app_state.h"
#include "slashvibe_dashboard_lvgl_plugin_switcher_flow.h"

/* Simulator host for the plugin switcher. It plays the Mac: it lists
 * plugins, decodes the real device screens of four of them (see
 * assets/plugin_previews), sends 224 x 224 thumbnails, and
 * "streams" a plugin by drawing its frame over the Dashboard, the way the
 * Vendor JPEG path takes the panel on a device. */

typedef enum {
    SV_SIM_PLUGIN_SET_NONE = 0,
    SV_SIM_PLUGIN_SET_ONE,
    SV_SIM_PLUGIN_SET_FOUR,
    SV_SIM_PLUGIN_SET_EIGHT,
    SV_SIM_PLUGIN_SET_TWENTY,
} sv_sim_plugin_set_t;

typedef struct {
    sv_plugin_switcher_event_t event;
    uint32_t id;
} sv_sim_plugin_event_t;

typedef struct {
    sv_dashboard_lvgl_plugin_switcher_flow_t flow;
    lv_obj_t *stream;
    lv_draw_buf_t stream_buffer;
    uint8_t *stream_pixels;
    /* One decoded 400 x 240 plugin preview. */
    lv_draw_buf_t preview_buffer;
    uint8_t *preview_pixels;
    lv_obj_t *canvas;
    uint8_t *thumbnails[SV_PLUGIN_SWITCHER_PLUGIN_MAX];
    uint32_t serials[SV_PLUGIN_SWITCHER_PLUGIN_MAX];
    sv_plugin_switcher_item_t plugins[SV_PLUGIN_SWITCHER_PLUGIN_MAX];
    size_t plugin_count;
    uint32_t revision;
    bool catalog_valid;
    /* Simulated host: what it streams and what it was asked to stream. */
    bool streaming;
    uint32_t streaming_id;
    bool stream_pending;
    uint32_t stream_pending_id;
    uint32_t stream_due_ms;
    /* When false the host never starts a stream (timeout check). */
    bool host_streams;
    bool session_list_requested;
    sv_sim_plugin_event_t events[32];
    size_t event_count;
    uint32_t now_ms;
} sv_sim_plugin_switcher_t;

/* Host round trip before a requested stream shows. */
#define SV_SIM_PLUGIN_STREAM_DELAY_MS 120U

/* Run the firmware input adapter checks on a temporary view during capture. */
bool sv_sim_plugin_switcher_check_runtime(lv_obj_t *parent);
bool sv_sim_plugin_switcher_create(sv_sim_plugin_switcher_t *sim,
                                   lv_obj_t *parent,
                                   bool reduced_motion);
/* Lists a plugin set; Lyrics cannot start. NONE withdraws the catalog. */
void sv_sim_plugin_switcher_set_plugins(sv_sim_plugin_switcher_t *sim,
                                        sv_sim_plugin_set_t set,
                                        uint32_t now_ms);
/* Drops one plugin from the catalog, as when it is disabled. */
void sv_sim_plugin_switcher_remove(sv_sim_plugin_switcher_t *sim, uint32_t id, uint32_t now_ms);
/* KEY4 anywhere, and joystick or KEY2/KEY3 while open. Returns true when
 * the switcher consumed the input. */
bool sv_sim_plugin_switcher_input(sv_sim_plugin_switcher_t *sim,
                                  sv_plugin_switcher_input_t input,
                                  uint32_t now_ms);
/* Advances motion, the simulated host, the top bar and the Agent Monitor face. */
void sv_sim_plugin_switcher_tick(sv_sim_plugin_switcher_t *sim,
                                 const sv_app_workspace_t *workspace,
                                 uint32_t now_ms);
uint32_t sv_sim_plugin_switcher_id_of(const sv_sim_plugin_switcher_t *sim, const char *name);
bool sv_sim_plugin_switcher_last_event(const sv_sim_plugin_switcher_t *sim,
                                       sv_plugin_switcher_event_t event,
                                       uint32_t id);
void sv_sim_plugin_switcher_destroy(sv_sim_plugin_switcher_t *sim);
