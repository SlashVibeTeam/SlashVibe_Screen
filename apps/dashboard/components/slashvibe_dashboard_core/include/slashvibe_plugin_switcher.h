#pragma once

#include "slashvibe_hostlink_plugins.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Plugin switcher model: which card has focus in the row or the overview.
 *
 * Card 0 is always Agent Monitor (ID 0). The plugins follow in the order the
 * host lists them. The row keeps the focused card in the middle and wraps
 * from three cards up; the 5 x 3 overview does not wrap and scrolls by whole
 * rows. Pure state and geometry: no LVGL, no I/O, any task. */

#define SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID 0U
#define SV_PLUGIN_SWITCHER_PLUGIN_MAX SLASHVIBE_HOSTLINK_PLUGIN_MAX
#define SV_PLUGIN_SWITCHER_ITEM_MAX (SV_PLUGIN_SWITCHER_PLUGIN_MAX + 1U)
#define SV_PLUGIN_SWITCHER_NAME_MAX SLASHVIBE_HOSTLINK_PLUGIN_NAME_MAX
#define SV_PLUGIN_SWITCHER_GRID_COLUMNS 5U
#define SV_PLUGIN_SWITCHER_GRID_ROWS 3U

/* Geometry of the approved prototype, centered in the visible width. The
 * renderer checks that this width matches the screen. */
#define SV_PLUGIN_SWITCHER_SCREEN_W 755
#define SV_PLUGIN_SWITCHER_ROW_CARD 220
#define SV_PLUGIN_SWITCHER_ROW_PITCH 236
#define SV_PLUGIN_SWITCHER_ROW_CENTER_X \
    ((SV_PLUGIN_SWITCHER_SCREEN_W - SV_PLUGIN_SWITCHER_ROW_CARD) / 2)
#define SV_PLUGIN_SWITCHER_ROW_Y 110
#define SV_PLUGIN_SWITCHER_GRID_CARD 108
#define SV_PLUGIN_SWITCHER_GRID_PITCH_X 132
#define SV_PLUGIN_SWITCHER_GRID_PITCH_Y 142
#define SV_PLUGIN_SWITCHER_GRID_X \
    ((SV_PLUGIN_SWITCHER_SCREEN_W - SV_PLUGIN_SWITCHER_GRID_CARD - \
      4 * SV_PLUGIN_SWITCHER_GRID_PITCH_X) / 2)
#define SV_PLUGIN_SWITCHER_GRID_Y 58

typedef enum {
    SV_PLUGIN_SWITCHER_HIDDEN = 0,
    SV_PLUGIN_SWITCHER_ROW,
    SV_PLUGIN_SWITCHER_GRID,
} sv_plugin_switcher_mode_t;

typedef enum {
    SV_PLUGIN_SWITCHER_INPUT_LEFT = 0,
    SV_PLUGIN_SWITCHER_INPUT_RIGHT,
    SV_PLUGIN_SWITCHER_INPUT_UP,
    SV_PLUGIN_SWITCHER_INPUT_DOWN,
    SV_PLUGIN_SWITCHER_INPUT_KEY2,
    SV_PLUGIN_SWITCHER_INPUT_KEY3,
    SV_PLUGIN_SWITCHER_INPUT_KEY4,
} sv_plugin_switcher_input_t;

typedef enum {
    /* Not open, or the input has no meaning here (for example Up in the row). */
    SV_PLUGIN_SWITCHER_RESULT_IGNORED = 0,
    /* Focus stayed because it is at the edge of the overview. */
    SV_PLUGIN_SWITCHER_RESULT_AT_EDGE,
    SV_PLUGIN_SWITCHER_RESULT_MOVED,
    SV_PLUGIN_SWITCHER_RESULT_TO_GRID,
    /* KEY2: the switcher closed; enter the focused card. */
    SV_PLUGIN_SWITCHER_RESULT_ENTER,
    /* KEY3, or KEY4 in the overview: the switcher closed; return to the
     * origin page. */
    SV_PLUGIN_SWITCHER_RESULT_CLOSE,
} sv_plugin_switcher_result_t;

typedef struct {
    uint32_t id;
    bool cannot_start;
    char name[SV_PLUGIN_SWITCHER_NAME_MAX + 1U];
} sv_plugin_switcher_item_t;

typedef struct {
    sv_plugin_switcher_item_t items[SV_PLUGIN_SWITCHER_ITEM_MAX];
    uint8_t count;
    sv_plugin_switcher_mode_t mode;
    uint8_t focus;
    /* First overview row on screen. */
    uint8_t first_row;
    /* Page that was showing when the switcher opened. */
    uint32_t origin_id;
} sv_plugin_switcher_t;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t size;
    /* 0 transparent, 255 opaque. */
    uint8_t opa;
    bool visible;
} sv_plugin_switcher_card_geometry_t;

typedef struct {
    bool visible;
    int32_t track_x;
    int32_t track_y;
    int32_t track_w;
    int32_t track_h;
    int32_t thumb_y;
    int32_t thumb_h;
} sv_plugin_switcher_scrollbar_t;

/* Leaves only the Agent Monitor card. */
void sv_plugin_switcher_init(sv_plugin_switcher_t *switcher);
/* Replaces the plugins after Agent Monitor. Keeps focus and origin on the
 * same IDs; a focused plugin that left falls back to Agent Monitor. Entries
 * beyond SV_PLUGIN_SWITCHER_PLUGIN_MAX are dropped. Returns true on change. */
bool sv_plugin_switcher_set_plugins(sv_plugin_switcher_t *switcher,
                                    const sv_plugin_switcher_item_t *plugins,
                                    size_t count);
/* Opens the row with focus on the origin card, or Agent Monitor when the
 * origin is not listed. */
void sv_plugin_switcher_open(sv_plugin_switcher_t *switcher, uint32_t origin_id);
void sv_plugin_switcher_close(sv_plugin_switcher_t *switcher);
bool sv_plugin_switcher_is_open(const sv_plugin_switcher_t *switcher);
sv_plugin_switcher_result_t sv_plugin_switcher_handle(sv_plugin_switcher_t *switcher,
                                                      sv_plugin_switcher_input_t input);
const sv_plugin_switcher_item_t *sv_plugin_switcher_focused(
    const sv_plugin_switcher_t *switcher);
/* Index of the item with this ID, or -1. */
int sv_plugin_switcher_find(const sv_plugin_switcher_t *switcher, uint32_t id);

/* Card geometry while morphing from the row (progress 0) to the overview
 * (progress 65535), following the prototype: row cards shrink and fly to
 * their cells; the other cards grow in their cells in the second half. */
sv_plugin_switcher_card_geometry_t sv_plugin_switcher_card_geometry(
    const sv_plugin_switcher_t *switcher, size_t index, uint16_t progress_q16);
/* Row slot of a card relative to the focus (-2..2), or false when the row
 * does not show it. */
bool sv_plugin_switcher_row_slot(const sv_plugin_switcher_t *switcher, size_t index,
                                 int32_t *out_slot);
sv_plugin_switcher_scrollbar_t sv_plugin_switcher_scrollbar(
    const sv_plugin_switcher_t *switcher);
/* Ease-out cubic, as in the prototype. */
uint16_t sv_plugin_switcher_ease_q16(uint16_t linear_q16);

#ifdef __cplusplus
}
#endif
