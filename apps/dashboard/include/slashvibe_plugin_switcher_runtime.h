#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"
#include "slashvibe_action_input.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Dashboard side of the plugin switcher: feeds the shared switcher flow from
 * the HostLink plugin catalog and thumbnails, routes KEY4 and the switcher
 * keys, and reports the switcher events to the host. All functions run on
 * the UI task. Without a host catalog the switcher is unavailable and KEY4
 * keeps its earlier route. */

/* Creates the hidden overlay as the last child of parent. */
bool sv_plugin_switcher_runtime_create(lv_obj_t *parent);
/* True when the bound host sent a catalog. Reads it first. */
bool sv_plugin_switcher_runtime_available(uint32_t now_ms);
/* Input for the switcher while it is open or covers the Dashboard. Returns
 * true when it consumed the input. */
bool sv_plugin_switcher_runtime_handle_input(slashvibe_action_input_t input, uint32_t now_ms);
/* KEY4 over the Dashboard. Returns false when the switcher is unavailable. */
bool sv_plugin_switcher_runtime_open(uint32_t now_ms);
/* KEY4 while a plugin streams: open on the streamed plugin and leave the
 * stream. If leaving fails, the switcher closes back to the plugin. */
bool sv_plugin_switcher_runtime_open_over_stream(uint32_t now_ms,
                                                 esp_err_t (*leave_stream)(void));
/* A host stream took the panel. */
void sv_plugin_switcher_runtime_stream_started(void);
/* Catalog, top bar, faces and motion. Call every UI tick. */
void sv_plugin_switcher_runtime_tick(uint32_t now_ms);
bool sv_plugin_switcher_runtime_is_animating(void);

#ifdef __cplusplus
}
#endif
