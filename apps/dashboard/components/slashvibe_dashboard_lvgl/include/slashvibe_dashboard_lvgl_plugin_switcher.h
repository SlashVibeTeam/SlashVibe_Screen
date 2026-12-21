#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"
#include "slashvibe_app_state.h"
#include "slashvibe_plugin_switcher.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Plugin switcher view: the row, the 5 x 3 overview and the morph between
 * them, drawn over the whole screen from a sv_plugin_switcher_t model.
 *
 * Every card face is a 224 x 224 RGB565 image. Agent Monitor draws a small
 * session list; a plugin shows the thumbnail the host sent, or its name until
 * one arrives. The view also shows the full-screen Can't start page for a
 * plugin that cannot run. UI task only. */

#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_SIDE 224U
#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_ROWS 4U
#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_TITLE_MAX 63U
/* Default timings; both wait for tuning on hardware. */
#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH_MS 280U
#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS 200U
#define SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FOCUS_COLOR 0x72FF47

typedef enum {
    SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN = 0,
    SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW,
    SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID,
    SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH,
    /* Closed but still on screen while the host starts a plugin stream. */
    SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD,
    /* Full-screen page for a plugin that cannot start. */
    SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_PAGE,
} sv_dashboard_lvgl_plugin_switcher_phase_t;

typedef struct {
    const lv_font_t *bar;
    const lv_font_t *bar_strong;
    const lv_font_t *label;
    const lv_font_t *label_focus;
    const lv_font_t *grid_label;
    const lv_font_t *grid_label_focus;
    const lv_font_t *face_title;
    const lv_font_t *face_name;
    const lv_font_t *page_title;
    const lv_font_t *page_caption;
    bool reduced_motion;
    /* Face pixel storage, 100 KiB per card. Firmware passes PSRAM. */
    void *(*alloc_pixels)(size_t size);
    void (*free_pixels)(void *pixels);
} sv_dashboard_lvgl_plugin_switcher_config_t;

/* Top bar: session counts on the left, controller battery and host clock on
 * the right. Invalid values are left out. */
typedef struct {
    uint16_t waiting;
    uint16_t working;
    uint16_t ready;
    uint16_t idle;
    bool battery_valid;
    uint8_t battery_percent;
    bool clock_valid;
    uint16_t clock_minutes;
} sv_dashboard_lvgl_plugin_switcher_status_t;

typedef struct {
    uint32_t color_rgb;
    bool focused;
    char title[SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_TITLE_MAX + 1U];
} sv_dashboard_lvgl_plugin_switcher_face_row_t;

/* Agent Monitor card face: the first sessions of the list. */
typedef struct {
    uint8_t count;
    sv_dashboard_lvgl_plugin_switcher_face_row_t
        rows[SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_ROWS];
} sv_dashboard_lvgl_plugin_switcher_agent_face_t;

/* Copies the newest thumbnail of plugin id into dst (224 rows of stride
 * bytes, RGB565 little-endian) when it differs from *inout_serial, and
 * updates the serial. Returns true when it copied. */
typedef bool (*sv_dashboard_lvgl_plugin_switcher_face_source_t)(
    uint32_t id, uint32_t *inout_serial, uint8_t *dst, size_t stride, void *context);

typedef struct {
    /* Rounded, outlined card that clips the face image. */
    lv_obj_t *frame;
    lv_obj_t *image;
    lv_obj_t *label;
    lv_draw_buf_t buffer;
    void *pixels;
    uint32_t id;
    uint32_t serial;
    bool name_face;
    /* The face is drawn dimmed: the plugin cannot start. */
    bool dimmed;
} sv_dashboard_lvgl_plugin_switcher_card_t;

typedef struct {
    sv_dashboard_lvgl_plugin_switcher_config_t config;
    lv_obj_t *root;
    lv_obj_t *counts;
    lv_obj_t *count_labels[4];
    lv_obj_t *clock_group;
    lv_obj_t *battery;
    lv_obj_t *clock;
    lv_obj_t *ring;
    lv_obj_t *status;
    lv_obj_t *track;
    lv_obj_t *thumb;
    lv_obj_t *page;
    lv_obj_t *page_title;
    lv_obj_t *page_caption;
    lv_obj_t *canvas;
    sv_dashboard_lvgl_plugin_switcher_card_t cards[SV_PLUGIN_SWITCHER_ITEM_MAX];
    /* What is on screen; first_row trails the model during a morph. */
    sv_plugin_switcher_t view;
    sv_dashboard_lvgl_plugin_switcher_agent_face_t agent_face;
    sv_dashboard_lvgl_plugin_switcher_status_t status_values;
    sv_dashboard_lvgl_plugin_switcher_phase_t phase;
    bool agent_face_drawn;
    bool status_set;
    /* Card drawn above the focus ring, or -1. */
    int8_t raised_card;
    /* Overview first row to restore once a morph to the row ends. */
    uint8_t settled_first_row;
    /* Morph progress: 0 is the row, 65535 the overview. */
    uint16_t progress_q16;
    uint16_t morph_from_q16;
    uint16_t morph_to_q16;
    uint32_t morph_started_ms;
    /* Row slide after a focus move: card offset at the start, in px. */
    int32_t slide_from_px;
    int32_t slide_px;
    uint32_t slide_started_ms;
} sv_dashboard_lvgl_plugin_switcher_t;

/* Session counts and the Agent Monitor face from the task list. Only the
 * counts of status are written; battery and clock are left as they are.
 * Waiting covers Input and Approve; Error and Unknown are not counted. */
void sv_dashboard_lvgl_plugin_switcher_describe_workspace(
    const sv_app_workspace_t *workspace,
    uint64_t focus_task_id,
    sv_dashboard_lvgl_plugin_switcher_status_t *status,
    sv_dashboard_lvgl_plugin_switcher_agent_face_t *face);

/* Creates the hidden overlay as the last child of parent. Returns false
 * when an LVGL object cannot be created; destroy then frees what exists. */
bool sv_dashboard_lvgl_plugin_switcher_create(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_plugin_switcher_config_t *config);
void sv_dashboard_lvgl_plugin_switcher_destroy(sv_dashboard_lvgl_plugin_switcher_t *switcher);

/* Draws the model. Opening shows the row at once; a row/overview change
 * morphs; a row focus move slides. A closed model hides the overlay unless
 * it is held or showing the Can't start page. */
void sv_dashboard_lvgl_plugin_switcher_present(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const sv_plugin_switcher_t *model,
    uint32_t now_ms);
void sv_dashboard_lvgl_plugin_switcher_set_status(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const sv_dashboard_lvgl_plugin_switcher_status_t *status);
void sv_dashboard_lvgl_plugin_switcher_set_agent_face(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const sv_dashboard_lvgl_plugin_switcher_agent_face_t *face);
/* Pulls new plugin thumbnails through source; draws the plugin name on cards
 * without one. Call after present; until then a new card shows its color. */
void sv_dashboard_lvgl_plugin_switcher_refresh_faces(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    sv_dashboard_lvgl_plugin_switcher_face_source_t source,
    void *context);
/* Keep the closed switcher on screen until hide (see HOLD). */
void sv_dashboard_lvgl_plugin_switcher_hold(sv_dashboard_lvgl_plugin_switcher_t *switcher);
void sv_dashboard_lvgl_plugin_switcher_show_page(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const char *name);
/* Hide everything immediately, including the hold and the page. */
void sv_dashboard_lvgl_plugin_switcher_hide(sv_dashboard_lvgl_plugin_switcher_t *switcher);
/* Advance the morph or slide. Returns true while one runs. */
bool sv_dashboard_lvgl_plugin_switcher_step(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    uint32_t now_ms);
void sv_dashboard_lvgl_plugin_switcher_settle(sv_dashboard_lvgl_plugin_switcher_t *switcher);
sv_dashboard_lvgl_plugin_switcher_phase_t sv_dashboard_lvgl_plugin_switcher_phase(
    const sv_dashboard_lvgl_plugin_switcher_t *switcher);
bool sv_dashboard_lvgl_plugin_switcher_is_visible(
    const sv_dashboard_lvgl_plugin_switcher_t *switcher);

#ifdef __cplusplus
}
#endif
