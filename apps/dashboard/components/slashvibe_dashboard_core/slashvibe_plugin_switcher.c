#include "slashvibe_plugin_switcher.h"

#include <string.h>

enum {
    Q16_ONE = 65535,
    SCROLL_TRACK_X = 788,
    SCROLL_TRACK_Y = 64,
    SCROLL_TRACK_W = 6,
    SCROLL_TRACK_H = 400,
};

static void bump(sv_plugin_switcher_t *switcher)
{
    if(!++switcher->revision) ++switcher->revision;
}

static uint8_t row_count(const sv_plugin_switcher_t *switcher)
{
    return (uint8_t)((switcher->count + SV_PLUGIN_SWITCHER_GRID_COLUMNS - 1U) /
                     SV_PLUGIN_SWITCHER_GRID_COLUMNS);
}

static void keep_focus_visible(sv_plugin_switcher_t *switcher)
{
    const uint8_t row = (uint8_t)(switcher->focus / SV_PLUGIN_SWITCHER_GRID_COLUMNS);
    if(row < switcher->first_row) switcher->first_row = row;
    if(row >= switcher->first_row + SV_PLUGIN_SWITCHER_GRID_ROWS) {
        switcher->first_row = (uint8_t)(row - (SV_PLUGIN_SWITCHER_GRID_ROWS - 1U));
    }
}

void sv_plugin_switcher_init(sv_plugin_switcher_t *switcher)
{
    if(switcher == NULL) return;
    const uint32_t revision = switcher->revision;
    memset(switcher, 0, sizeof(*switcher));
    switcher->revision = revision;
    switcher->count = 1U;
    switcher->items[0].id = SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
    memcpy(switcher->items[0].name, "Agent Monitor", sizeof("Agent Monitor"));
    bump(switcher);
}

int sv_plugin_switcher_find(const sv_plugin_switcher_t *switcher, uint32_t id)
{
    if(switcher == NULL) return -1;
    for(uint8_t i = 0U; i < switcher->count; ++i) {
        if(switcher->items[i].id == id) return i;
    }
    return -1;
}

bool sv_plugin_switcher_set_plugins(sv_plugin_switcher_t *switcher,
                                    const sv_plugin_switcher_item_t *plugins,
                                    size_t count)
{
    if(switcher == NULL || (count > 0U && plugins == NULL)) return false;
    if(count > SV_PLUGIN_SWITCHER_PLUGIN_MAX) count = SV_PLUGIN_SWITCHER_PLUGIN_MAX;
    const bool same = switcher->count == count + 1U &&
        memcmp(&switcher->items[1], plugins, count * sizeof(*plugins)) == 0;
    if(same) return false;
    const uint32_t focus_id = switcher->items[switcher->focus].id;
    for(size_t i = 0U; i < count; ++i) {
        switcher->items[i + 1U] = plugins[i];
        switcher->items[i + 1U].name[SV_PLUGIN_SWITCHER_NAME_MAX] = '\0';
    }
    switcher->count = (uint8_t)(count + 1U);
    const int focus = sv_plugin_switcher_find(switcher, focus_id);
    switcher->focus = focus < 0 ? 0U : (uint8_t)focus;
    if(sv_plugin_switcher_find(switcher, switcher->origin_id) < 0) {
        switcher->origin_id = SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
    }
    const uint8_t rows = row_count(switcher);
    if(rows <= SV_PLUGIN_SWITCHER_GRID_ROWS) {
        switcher->first_row = 0U;
    } else if(switcher->first_row > rows - SV_PLUGIN_SWITCHER_GRID_ROWS) {
        switcher->first_row = (uint8_t)(rows - SV_PLUGIN_SWITCHER_GRID_ROWS);
    }
    if(switcher->mode == SV_PLUGIN_SWITCHER_GRID) keep_focus_visible(switcher);
    bump(switcher);
    return true;
}

void sv_plugin_switcher_open(sv_plugin_switcher_t *switcher, uint32_t origin_id)
{
    if(switcher == NULL) return;
    const int origin = sv_plugin_switcher_find(switcher, origin_id);
    switcher->origin_id = origin < 0 ? SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID : origin_id;
    switcher->focus = origin < 0 ? 0U : (uint8_t)origin;
    switcher->first_row = 0U;
    switcher->mode = SV_PLUGIN_SWITCHER_ROW;
    bump(switcher);
}

void sv_plugin_switcher_close(sv_plugin_switcher_t *switcher)
{
    if(switcher == NULL || switcher->mode == SV_PLUGIN_SWITCHER_HIDDEN) return;
    switcher->mode = SV_PLUGIN_SWITCHER_HIDDEN;
    switcher->first_row = 0U;
    bump(switcher);
}

bool sv_plugin_switcher_is_open(const sv_plugin_switcher_t *switcher)
{
    return switcher != NULL && switcher->mode != SV_PLUGIN_SWITCHER_HIDDEN;
}

const sv_plugin_switcher_item_t *sv_plugin_switcher_focused(
    const sv_plugin_switcher_t *switcher)
{
    if(switcher == NULL || switcher->focus >= switcher->count) return NULL;
    return &switcher->items[switcher->focus];
}

static sv_plugin_switcher_result_t move_row(sv_plugin_switcher_t *switcher, int direction)
{
    const int count = switcher->count;
    int focus = switcher->focus + direction;
    if(count >= 3) {
        focus = (focus + count) % count;
    } else if(focus < 0 || focus >= count) {
        return SV_PLUGIN_SWITCHER_RESULT_AT_EDGE;
    }
    switcher->focus = (uint8_t)focus;
    bump(switcher);
    return SV_PLUGIN_SWITCHER_RESULT_MOVED;
}

static sv_plugin_switcher_result_t move_grid(sv_plugin_switcher_t *switcher,
                                             sv_plugin_switcher_input_t input)
{
    const uint8_t columns = SV_PLUGIN_SWITCHER_GRID_COLUMNS;
    const uint8_t row = (uint8_t)(switcher->focus / columns);
    const uint8_t column = (uint8_t)(switcher->focus % columns);
    const uint8_t last = (uint8_t)(switcher->count - 1U);
    uint8_t focus = switcher->focus;
    switch(input) {
    case SV_PLUGIN_SWITCHER_INPUT_LEFT:
        if(column > 0U) --focus;
        break;
    case SV_PLUGIN_SWITCHER_INPUT_RIGHT:
        if(column + 1U < columns && focus < last) ++focus;
        break;
    case SV_PLUGIN_SWITCHER_INPUT_UP:
        if(row > 0U) focus = (uint8_t)(focus - columns);
        break;
    case SV_PLUGIN_SWITCHER_INPUT_DOWN:
        if(row + 1U < row_count(switcher)) {
            focus = (uint8_t)(focus + columns);
            if(focus > last) focus = last;
        }
        break;
    default:
        return SV_PLUGIN_SWITCHER_RESULT_IGNORED;
    }
    if(focus == switcher->focus) return SV_PLUGIN_SWITCHER_RESULT_AT_EDGE;
    switcher->focus = focus;
    keep_focus_visible(switcher);
    bump(switcher);
    return SV_PLUGIN_SWITCHER_RESULT_MOVED;
}

sv_plugin_switcher_result_t sv_plugin_switcher_handle(sv_plugin_switcher_t *switcher,
                                                      sv_plugin_switcher_input_t input)
{
    if(!sv_plugin_switcher_is_open(switcher)) return SV_PLUGIN_SWITCHER_RESULT_IGNORED;
    switch(input) {
    case SV_PLUGIN_SWITCHER_INPUT_KEY2:
        sv_plugin_switcher_close(switcher);
        return SV_PLUGIN_SWITCHER_RESULT_ENTER;
    case SV_PLUGIN_SWITCHER_INPUT_KEY3:
        sv_plugin_switcher_close(switcher);
        return SV_PLUGIN_SWITCHER_RESULT_CLOSE;
    case SV_PLUGIN_SWITCHER_INPUT_KEY4:
        if(switcher->mode == SV_PLUGIN_SWITCHER_ROW) {
            switcher->mode = SV_PLUGIN_SWITCHER_GRID;
            keep_focus_visible(switcher);
            bump(switcher);
            return SV_PLUGIN_SWITCHER_RESULT_TO_GRID;
        }
        switcher->mode = SV_PLUGIN_SWITCHER_ROW;
        switcher->first_row = 0U;
        bump(switcher);
        return SV_PLUGIN_SWITCHER_RESULT_TO_ROW;
    default:
        break;
    }
    if(switcher->mode == SV_PLUGIN_SWITCHER_GRID) return move_grid(switcher, input);
    if(input == SV_PLUGIN_SWITCHER_INPUT_LEFT) return move_row(switcher, -1);
    if(input == SV_PLUGIN_SWITCHER_INPUT_RIGHT) return move_row(switcher, 1);
    return SV_PLUGIN_SWITCHER_RESULT_IGNORED;
}

bool sv_plugin_switcher_row_slot(const sv_plugin_switcher_t *switcher, size_t index,
                                 int32_t *out_slot)
{
    if(switcher == NULL || index >= switcher->count) return false;
    const int32_t count = switcher->count;
    const int32_t focus = switcher->focus;
    int32_t slot;
    if(count < 3) {
        slot = (int32_t)index - focus;
    } else {
        /* Five cards are visible from five items up, otherwise three. A card
         * claimed by the nearer slot is not repeated on the far side. */
        const int32_t reach = count >= 5 ? 2 : 1;
        bool found = false;
        slot = 0;
        for(int32_t distance = 0; distance <= reach && !found; ++distance) {
            for(int32_t sign = -1; sign <= 1 && !found; sign += 2) {
                const int32_t d = distance * sign;
                if((((focus + d) % count) + count) % count == (int32_t)index) {
                    slot = d;
                    found = true;
                }
            }
        }
        if(!found) return false;
    }
    if(out_slot != NULL) *out_slot = slot;
    return true;
}

static int32_t lerp(int32_t from, int32_t to, uint32_t q16)
{
    if(q16 >= Q16_ONE) return to;
    const int64_t scaled = (int64_t)(to - from) * q16;
    const int64_t half = scaled < 0 ? -(Q16_ONE / 2) : Q16_ONE / 2;
    return from + (int32_t)((scaled + half) / Q16_ONE);
}

sv_plugin_switcher_card_geometry_t sv_plugin_switcher_card_geometry(
    const sv_plugin_switcher_t *switcher, size_t index, uint16_t progress_q16)
{
    sv_plugin_switcher_card_geometry_t geometry = {0};
    if(switcher == NULL || index >= switcher->count) return geometry;
    const int32_t row = (int32_t)(index / SV_PLUGIN_SWITCHER_GRID_COLUMNS);
    const int32_t column = (int32_t)(index % SV_PLUGIN_SWITCHER_GRID_COLUMNS);
    const int32_t grid_x = SV_PLUGIN_SWITCHER_GRID_X + column * SV_PLUGIN_SWITCHER_GRID_PITCH_X;
    const int32_t grid_y = SV_PLUGIN_SWITCHER_GRID_Y +
        (row - switcher->first_row) * SV_PLUGIN_SWITCHER_GRID_PITCH_Y;
    const int32_t grid_size = SV_PLUGIN_SWITCHER_GRID_CARD;
    if(progress_q16 >= Q16_ONE &&
       (row < switcher->first_row ||
        row >= switcher->first_row + (int32_t)SV_PLUGIN_SWITCHER_GRID_ROWS)) {
        return geometry;
    }

    int32_t slot = 0;
    int32_t from_x, from_y, from_size;
    uint32_t k;
    uint32_t opa;
    if(sv_plugin_switcher_row_slot(switcher, index, &slot)) {
        from_x = SV_PLUGIN_SWITCHER_ROW_CENTER_X + slot * SV_PLUGIN_SWITCHER_ROW_PITCH;
        from_y = SV_PLUGIN_SWITCHER_ROW_Y;
        from_size = SV_PLUGIN_SWITCHER_ROW_CARD;
        k = progress_q16;
        opa = Q16_ONE;
    } else {
        /* Cards off the row grow from the centre of their cell. */
        from_x = grid_x + grid_size / 2;
        from_y = grid_y + grid_size / 2;
        from_size = 0;
        k = progress_q16 <= Q16_ONE / 2 ? 0U :
            (uint32_t)(progress_q16 - Q16_ONE / 2) * 2U;
        if(k > Q16_ONE) k = Q16_ONE;
        opa = k;
    }
    geometry.x = lerp(from_x, grid_x, k);
    geometry.y = lerp(from_y, grid_y, k);
    geometry.size = lerp(from_size, grid_size, k);
    geometry.opa = (uint8_t)((opa * 255U + Q16_ONE / 2) / Q16_ONE);
    geometry.visible = geometry.opa > 0U && geometry.size >= 2;
    return geometry;
}

sv_plugin_switcher_scrollbar_t sv_plugin_switcher_scrollbar(
    const sv_plugin_switcher_t *switcher)
{
    sv_plugin_switcher_scrollbar_t bar = {0};
    if(switcher == NULL) return bar;
    const int32_t rows = row_count(switcher);
    if(rows <= (int32_t)SV_PLUGIN_SWITCHER_GRID_ROWS) return bar;
    bar.visible = true;
    bar.track_x = SCROLL_TRACK_X;
    bar.track_y = SCROLL_TRACK_Y;
    bar.track_w = SCROLL_TRACK_W;
    bar.track_h = SCROLL_TRACK_H;
    bar.thumb_h = (SCROLL_TRACK_H * (int32_t)SV_PLUGIN_SWITCHER_GRID_ROWS + rows / 2) / rows;
    const int32_t span = rows - (int32_t)SV_PLUGIN_SWITCHER_GRID_ROWS;
    bar.thumb_y = ((SCROLL_TRACK_H - bar.thumb_h) * switcher->first_row + span / 2) / span;
    return bar;
}

uint16_t sv_plugin_switcher_ease_q16(uint16_t linear_q16)
{
    const uint64_t rest = (uint64_t)(Q16_ONE - linear_q16);
    const uint64_t cube = rest * rest * rest / ((uint64_t)Q16_ONE * Q16_ONE);
    return (uint16_t)(Q16_ONE - cube);
}
