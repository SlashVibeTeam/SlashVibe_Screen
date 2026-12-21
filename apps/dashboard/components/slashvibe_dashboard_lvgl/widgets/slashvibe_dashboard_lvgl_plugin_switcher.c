#include "slashvibe_dashboard_lvgl_plugin_switcher.h"

#include "src/misc/cache/instance/lv_image_cache.h"
#include "sv_lvgl_create.h"
#include "../internal/slashvibe_dashboard_lvgl_style_catalog.h"

#include <stdio.h>
#include <string.h>

enum {
    Q16_ONE = 65535,
    SCREEN_W = 800,
    SCREEN_H = 480,
    SIDE = SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_SIDE,
    /* Root children before the first card image: counts and clock. */
    FIRST_IMAGE_INDEX = 2,
    BAR_X = 30,
    BAR_Y = 20,
    BAR_GAP = 20,
    CARD_RADIUS = 12,
    RING_BORDER = 4,
    RING_SHADOW = 16,
    RING_SHADOW_OPA = 140,
    /* A card that cannot start shows at 40 %. The dimming is drawn into the
     * face pixels; a translucent face would blend wrongly in the corner
     * strips that the rounded frame clips through a layer. */
    DIM_FACE_OPA = 102,
    /* Card outline: the firmware's 2 px stroke in the inactive marker gray. */
    CARD_BORDER_W = 2,
    ROW_LABEL_W = 236,
    ROW_LABEL_GAP = 12,
    ROW_STATUS_GAP = 10,
    /* 124 in the prototype at 15 px; the 18 px font needs the full pitch. */
    GRID_LABEL_W = 130,
    GRID_LABEL_GAP = 6,
    PAGE_PAD = 30,
    PAGE_GAP = 12,
    FACE_ROW_Y = 14,
    FACE_ROW_PITCH = 52,
    FACE_ROW_H = 44,
    FACE_ROW_X = 8,
    FACE_ROW_RADIUS = 6,
    FACE_DOT = 12,
    FACE_NAME_PAD = 14,
};

#define COLOR_LABEL 0x8E8E8E
#define COLOR_FACE_TITLE 0xE7E7E7
/* SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE at 40 % over the dimmed face. */
#define COLOR_CARD_BORDER_DIM 0x1C1C1C
#define CANNOT_START_TEXT "Can\xE2\x80\x99t start"

static const uint32_t k_count_colors[4] = {
    SV_DASHBOARD_LVGL_COLOR_WAITING,
    SV_DASHBOARD_LVGL_COLOR_WORKING,
    SV_DASHBOARD_LVGL_COLOR_DONE,
    SV_DASHBOARD_LVGL_COLOR_IDLE,
};
static const char *const k_count_words[4] = {"waiting", "working", "ready", "idle"};

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *object = sv_lvgl_create(parent, SV_LVGL_CREATE_OBJECT);
    if(object == NULL) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return object;
}

static lv_obj_t *plain_label(lv_obj_t *parent, const lv_font_t *font, uint32_t rgb)
{
    lv_obj_t *label = sv_lvgl_create(parent, SV_LVGL_CREATE_LABEL);
    if(label == NULL) return NULL;
    lv_obj_clear_flag(label, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(rgb), 0);
    lv_label_set_text_static(label, "");
    return label;
}

static void set_hidden(lv_obj_t *object, bool hidden)
{
    if(object == NULL || lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if(hidden) lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static void set_text(lv_obj_t *label, const char *text)
{
    if(strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static lv_obj_t *flex_row(lv_obj_t *parent)
{
    lv_obj_t *row = plain_object(parent);
    if(row == NULL) return NULL;
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, BAR_GAP, 0);
    return row;
}

static bool create_bar(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    const sv_dashboard_lvgl_plugin_switcher_config_t *config = &switcher->config;
    switcher->counts = flex_row(switcher->root);
    if(switcher->counts == NULL) return false;
    lv_obj_set_pos(switcher->counts, BAR_X, BAR_Y);
    for(size_t i = 0U; i < 4U; ++i) {
        switcher->count_labels[i] = plain_label(switcher->counts, config->bar, k_count_colors[i]);
        if(switcher->count_labels[i] == NULL) return false;
    }
    switcher->clock_group = flex_row(switcher->root);
    if(switcher->clock_group == NULL) return false;
    lv_obj_align(switcher->clock_group, LV_ALIGN_TOP_RIGHT, -BAR_X, BAR_Y);
    switcher->battery = plain_label(switcher->clock_group, config->bar, COLOR_LABEL);
    switcher->clock = plain_label(switcher->clock_group, config->bar_strong,
                                  SV_DASHBOARD_LVGL_COLOR_TEXT);
    return switcher->battery != NULL && switcher->clock != NULL;
}

static bool create_cards(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    for(size_t i = 0U; i < SV_PLUGIN_SWITCHER_ITEM_MAX; ++i) {
        /* The frame clips the scaled face to its rounded corners; an image's
         * own radius would follow the unscaled 224 px face. */
        lv_obj_t *frame = plain_object(switcher->root);
        if(frame == NULL) return false;
        lv_obj_set_style_radius(frame, CARD_RADIUS, 0);
        lv_obj_set_style_clip_corner(frame, true, 0);
        lv_obj_set_style_bg_color(frame, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_ROW), 0);
        lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
        /* Drawn over the face, so a black plugin frame still shows its card. */
        lv_obj_set_style_border_color(frame,
            lv_color_hex(SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE), 0);
        lv_obj_set_style_border_post(frame, true, 0);
        lv_obj_add_flag(frame, LV_OBJ_FLAG_HIDDEN);
        lv_obj_t *image = sv_lvgl_create(frame, SV_LVGL_CREATE_IMAGE);
        if(image == NULL) return false;
        lv_obj_clear_flag(image, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_TOP_LEFT);
        lv_image_set_pivot(image, 0, 0);
        lv_obj_set_pos(image, 0, 0);
        switcher->cards[i].frame = frame;
        switcher->cards[i].image = image;
    }
    switcher->ring = plain_object(switcher->root);
    if(switcher->ring == NULL) return false;
    lv_obj_set_style_border_width(switcher->ring, RING_BORDER, 0);
    lv_obj_set_style_border_color(switcher->ring,
        lv_color_hex(SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FOCUS_COLOR), 0);
    lv_obj_set_style_border_opa(switcher->ring, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(switcher->ring, RING_SHADOW, 0);
    lv_obj_set_style_shadow_color(switcher->ring,
        lv_color_hex(SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FOCUS_COLOR), 0);
    lv_obj_set_style_shadow_opa(switcher->ring, RING_SHADOW_OPA, 0);
    lv_obj_add_flag(switcher->ring, LV_OBJ_FLAG_HIDDEN);
    for(size_t i = 0U; i < SV_PLUGIN_SWITCHER_ITEM_MAX; ++i) {
        lv_obj_t *label = plain_label(switcher->root, switcher->config.label, COLOR_LABEL);
        if(label == NULL) return false;
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        switcher->cards[i].label = label;
    }
    switcher->status = plain_label(switcher->root, switcher->config.label,
                                   SV_DASHBOARD_LVGL_COLOR_ERROR);
    if(switcher->status == NULL) return false;
    lv_label_set_text_static(switcher->status, CANNOT_START_TEXT);
    lv_obj_add_flag(switcher->status, LV_OBJ_FLAG_HIDDEN);
    return true;
}

static bool create_scrollbar(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    switcher->track = plain_object(switcher->root);
    if(switcher->track == NULL) return false;
    lv_obj_set_style_bg_color(switcher->track, lv_color_hex(0x414141), 0);
    lv_obj_set_style_bg_opa(switcher->track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(switcher->track, 3, 0);
    switcher->thumb = plain_object(switcher->track);
    if(switcher->thumb == NULL) return false;
    lv_obj_set_style_bg_color(switcher->thumb, lv_color_hex(0xCCCCCC), 0);
    lv_obj_set_style_bg_opa(switcher->thumb, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(switcher->thumb, 3, 0);
    lv_obj_add_flag(switcher->track, LV_OBJ_FLAG_HIDDEN);
    return true;
}

static bool create_page(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    switcher->page = plain_object(switcher->root);
    if(switcher->page == NULL) return false;
    lv_obj_set_size(switcher->page, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(switcher->page, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(switcher->page, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(switcher->page, PAGE_PAD, 0);
    lv_obj_set_style_pad_row(switcher->page, PAGE_GAP, 0);
    lv_obj_set_flex_flow(switcher->page, LV_FLEX_FLOW_COLUMN);
    switcher->page_title = plain_label(switcher->page, switcher->config.page_title,
                                       SV_DASHBOARD_LVGL_COLOR_TEXT);
    switcher->page_caption = plain_label(switcher->page, switcher->config.page_caption,
                                         SV_DASHBOARD_LVGL_COLOR_ERROR);
    if(switcher->page_title == NULL || switcher->page_caption == NULL) return false;
    lv_label_set_text_static(switcher->page_caption, CANNOT_START_TEXT);
    lv_obj_add_flag(switcher->page, LV_OBJ_FLAG_HIDDEN);
    return true;
}

bool sv_dashboard_lvgl_plugin_switcher_create(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    lv_obj_t *parent,
    const sv_dashboard_lvgl_plugin_switcher_config_t *config)
{
    if(switcher == NULL || parent == NULL || config == NULL) return false;
    memset(switcher, 0, sizeof(*switcher));
    switcher->config = *config;
    switcher->raised_card = -1;
    sv_plugin_switcher_init(&switcher->view);
    switcher->view.mode = SV_PLUGIN_SWITCHER_HIDDEN;
    switcher->root = plain_object(parent);
    if(switcher->root == NULL) return false;
    lv_obj_set_size(switcher->root, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(switcher->root, lv_color_hex(SV_DASHBOARD_LVGL_COLOR_SCREEN), 0);
    lv_obj_set_style_bg_opa(switcher->root, LV_OPA_COVER, 0);
    lv_obj_add_flag(switcher->root, LV_OBJ_FLAG_HIDDEN);
    if(!create_bar(switcher) || !create_cards(switcher) || !create_scrollbar(switcher)) {
        return false;
    }
    switcher->canvas = lv_canvas_create(switcher->root);
    if(switcher->canvas == NULL) return false;
    lv_obj_add_flag(switcher->canvas, LV_OBJ_FLAG_HIDDEN);
    return create_page(switcher);
}

void sv_dashboard_lvgl_plugin_switcher_destroy(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    if(switcher == NULL) return;
    if(switcher->root != NULL) lv_obj_delete(switcher->root);
    for(size_t i = 0U; i < SV_PLUGIN_SWITCHER_ITEM_MAX; ++i) {
        sv_dashboard_lvgl_plugin_switcher_card_t *card = &switcher->cards[i];
        if(card->pixels != NULL) {
            lv_image_cache_drop(&card->buffer);
            if(switcher->config.free_pixels != NULL) switcher->config.free_pixels(card->pixels);
        }
    }
    memset(switcher, 0, sizeof(*switcher));
}

/* ---- card faces -------------------------------------------------------- */

static bool ensure_pixels(sv_dashboard_lvgl_plugin_switcher_t *switcher,
                          sv_dashboard_lvgl_plugin_switcher_card_t *card)
{
    if(card->pixels != NULL) return true;
    if(switcher->config.alloc_pixels == NULL) return false;
    const uint32_t stride = lv_draw_buf_width_to_stride(SIDE, LV_COLOR_FORMAT_RGB565);
    const size_t size = (size_t)stride * SIDE;
    card->pixels = switcher->config.alloc_pixels(size);
    if(card->pixels == NULL) return false;
    memset(card->pixels, 0, size);
    if(lv_draw_buf_init(&card->buffer, SIDE, SIDE, LV_COLOR_FORMAT_RGB565, stride,
                        card->pixels, (uint32_t)size) != LV_RESULT_OK) {
        if(switcher->config.free_pixels != NULL) switcher->config.free_pixels(card->pixels);
        card->pixels = NULL;
        return false;
    }
    lv_image_set_src(card->image, &card->buffer);
    return true;
}

static void face_changed(sv_dashboard_lvgl_plugin_switcher_card_t *card)
{
    lv_image_cache_drop(&card->buffer);
    lv_obj_invalidate(card->image);
}

/* rgb at opa over black. */
static uint32_t dim_rgb(uint32_t rgb, lv_opa_t opa)
{
    const uint32_t r = ((rgb >> 16) & 0xFFU) * opa / 255U;
    const uint32_t g = ((rgb >> 8) & 0xFFU) * opa / 255U;
    const uint32_t b = (rgb & 0xFFU) * opa / 255U;
    return (r << 16) | (g << 8) | b;
}

static void fill(lv_layer_t *layer, int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                 uint32_t rgb, int32_t radius)
{
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_color_hex(rgb);
    rect.bg_opa = LV_OPA_COVER;
    rect.radius = radius;
    const lv_area_t area = {x1, y1, x2, y2};
    lv_draw_rect(layer, &rect, &area);
}

static void text(lv_layer_t *layer, const char *value, const lv_font_t *font, uint32_t rgb,
                 int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    if(font == NULL || value == NULL || value[0] == '\0') return;
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.text = value;
    label.font = font;
    label.color = lv_color_hex(rgb);
    const lv_area_t area = {x1, y1, x2, y2};
    lv_draw_label(layer, &label, &area);
}

static int32_t text_width(const char *value, const lv_font_t *font)
{
    lv_point_t size;
    lv_text_get_size(&size, value, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* One line: cut whole UTF-8 characters and end with an ellipsis. */
static void fit_line(char *out, size_t capacity, const char *value, const lv_font_t *font,
                     int32_t max_width)
{
    snprintf(out, capacity, "%s", value);
    if(font == NULL || text_width(out, font) <= max_width) return;
    size_t length = strlen(out);
    while(length > 0U) {
        do {
            --length;
        } while(length > 0U && ((unsigned char)out[length] & 0xC0U) == 0x80U);
        if(length + 4U > capacity) continue;
        memcpy(out + length, "\xE2\x80\xA6", 4U);
        if(text_width(out, font) <= max_width) return;
    }
    out[0] = '\0';
}

static void draw_agent_face(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    sv_dashboard_lvgl_plugin_switcher_card_t *card = &switcher->cards[0];
    if(!ensure_pixels(switcher, card)) return;
    const sv_dashboard_lvgl_plugin_switcher_agent_face_t *face = &switcher->agent_face;
    /* Label text must live until the layer finishes. */
    char titles[SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_ROWS]
               [SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_TITLE_MAX + 4U];
    lv_canvas_set_draw_buf(switcher->canvas, &card->buffer);
    lv_layer_t layer;
    lv_canvas_init_layer(switcher->canvas, &layer);
    fill(&layer, 0, 0, SIDE - 1, SIDE - 1, SV_DASHBOARD_LVGL_COLOR_SCREEN, 0);
    if(face->count == 0U) {
        text(&layer, "No sessions", switcher->config.face_title, COLOR_LABEL,
             FACE_NAME_PAD, FACE_ROW_Y + 12, SIDE - FACE_NAME_PAD, SIDE - 1);
    }
    for(uint8_t i = 0U; i < face->count && i < SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_ROWS; ++i) {
        const sv_dashboard_lvgl_plugin_switcher_face_row_t *row = &face->rows[i];
        const int32_t y = FACE_ROW_Y + i * FACE_ROW_PITCH;
        if(row->focused) {
            fill(&layer, FACE_ROW_X - 2, y - 2, SIDE - FACE_ROW_X + 1, y + FACE_ROW_H + 1,
                 SV_DASHBOARD_LVGL_COLOR_SELECTION, FACE_ROW_RADIUS + 2);
        }
        fill(&layer, FACE_ROW_X, y, SIDE - FACE_ROW_X - 1, y + FACE_ROW_H - 1,
             SV_DASHBOARD_LVGL_COLOR_ROW, FACE_ROW_RADIUS);
        fill(&layer, FACE_ROW_X, y, FACE_ROW_X + 36, y + FACE_ROW_H - 1,
             SV_DASHBOARD_LVGL_COLOR_STATUS_PANEL, FACE_ROW_RADIUS);
        const int32_t dot_x = FACE_ROW_X + (36 - FACE_DOT) / 2;
        const int32_t dot_y = y + (FACE_ROW_H - FACE_DOT) / 2;
        fill(&layer, dot_x, dot_y, dot_x + FACE_DOT - 1, dot_y + FACE_DOT - 1,
             row->color_rgb, FACE_DOT / 2);
        const int32_t line_h = switcher->config.face_title != NULL ?
            lv_font_get_line_height(switcher->config.face_title) : 0;
        const int32_t title_x = FACE_ROW_X + 48;
        const int32_t title_right = SIDE - FACE_ROW_X - 8;
        fit_line(titles[i], sizeof(titles[i]), row->title, switcher->config.face_title,
                 title_right - title_x);
        text(&layer, titles[i], switcher->config.face_title, COLOR_FACE_TITLE,
             title_x, y + (FACE_ROW_H - line_h) / 2, title_right, y + (FACE_ROW_H + line_h) / 2);
    }
    lv_canvas_finish_layer(switcher->canvas, &layer);
    face_changed(card);
    switcher->agent_face_drawn = true;
}

static void draw_name_face(sv_dashboard_lvgl_plugin_switcher_t *switcher, size_t index)
{
    sv_dashboard_lvgl_plugin_switcher_card_t *card = &switcher->cards[index];
    if(!ensure_pixels(switcher, card)) return;
    lv_canvas_set_draw_buf(switcher->canvas, &card->buffer);
    lv_layer_t layer;
    lv_canvas_init_layer(switcher->canvas, &layer);
    const lv_opa_t opa = card->dimmed ? DIM_FACE_OPA : LV_OPA_COVER;
    fill(&layer, 0, 0, SIDE - 1, SIDE - 1, dim_rgb(SV_DASHBOARD_LVGL_COLOR_ROW, opa), 0);
    text(&layer, switcher->view.items[index].name, switcher->config.face_name,
         dim_rgb(SV_DASHBOARD_LVGL_COLOR_TEXT, opa), FACE_NAME_PAD, FACE_NAME_PAD,
         SIDE - FACE_NAME_PAD, SIDE - FACE_NAME_PAD);
    lv_canvas_finish_layer(switcher->canvas, &layer);
    face_changed(card);
    card->name_face = true;
}

/* Darkens a copied thumbnail of a card that cannot start, in place. */
static void dim_pixels(sv_dashboard_lvgl_plugin_switcher_card_t *card)
{
    const uint32_t stride = card->buffer.header.stride;
    for(uint32_t y = 0U; y < SIDE; ++y) {
        uint16_t *row = (uint16_t *)((uint8_t *)card->pixels + y * stride);
        for(uint32_t x = 0U; x < SIDE; ++x) {
            const uint32_t p = row[x];
            const uint32_t r = ((p >> 11) & 0x1FU) * DIM_FACE_OPA / 255U;
            const uint32_t g = ((p >> 5) & 0x3FU) * DIM_FACE_OPA / 255U;
            const uint32_t b = (p & 0x1FU) * DIM_FACE_OPA / 255U;
            row[x] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
}

static void sync_cards(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    const sv_plugin_switcher_t *view = &switcher->view;
    for(size_t i = 0U; i < view->count; ++i) {
        sv_dashboard_lvgl_plugin_switcher_card_t *card = &switcher->cards[i];
        const sv_plugin_switcher_item_t *item = &view->items[i];
        if(card->id != item->id || card->dimmed != item->cannot_start ||
           strcmp(lv_label_get_text(card->label), item->name) != 0) {
            card->id = item->id;
            card->dimmed = item->cannot_start;
            card->serial = 0U;
            card->name_face = false;
            set_text(card->label, item->name);
        }
        if(i == 0U && !switcher->agent_face_drawn) draw_agent_face(switcher);
    }
}

void sv_dashboard_lvgl_plugin_switcher_set_agent_face(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const sv_dashboard_lvgl_plugin_switcher_agent_face_t *face)
{
    if(switcher == NULL || face == NULL) return;
    if(switcher->agent_face_drawn && memcmp(&switcher->agent_face, face, sizeof(*face)) == 0) {
        return;
    }
    switcher->agent_face = *face;
    switcher->agent_face_drawn = false;
    if(sv_dashboard_lvgl_plugin_switcher_is_visible(switcher)) draw_agent_face(switcher);
}

void sv_dashboard_lvgl_plugin_switcher_refresh_faces(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    sv_dashboard_lvgl_plugin_switcher_face_source_t source,
    void *context)
{
    if(switcher == NULL || source == NULL) return;
    for(size_t i = 1U; i < switcher->view.count; ++i) {
        sv_dashboard_lvgl_plugin_switcher_card_t *card = &switcher->cards[i];
        if(card->id != switcher->view.items[i].id || !ensure_pixels(switcher, card)) continue;
        uint32_t serial = card->serial;
        if(source(card->id, &serial, card->pixels, card->buffer.header.stride, context)) {
            card->serial = serial;
            card->name_face = false;
            if(card->dimmed) dim_pixels(card);
            face_changed(card);
        } else if(card->serial == 0U && !card->name_face) {
            /* No thumbnail yet: the card shows the plugin name. */
            draw_name_face(switcher, i);
        }
    }
}

void sv_dashboard_lvgl_plugin_switcher_describe_workspace(
    const sv_app_workspace_t *workspace,
    uint64_t focus_task_id,
    sv_dashboard_lvgl_plugin_switcher_status_t *status,
    sv_dashboard_lvgl_plugin_switcher_agent_face_t *face)
{
    if(status != NULL) {
        status->waiting = status->working = status->ready = status->idle = 0U;
    }
    if(face != NULL) memset(face, 0, sizeof(*face));
    const uint8_t count = sv_app_workspace_count(workspace);
    for(uint8_t i = 0U; i < count; ++i) {
        const sv_host_task_t *task = sv_app_workspace_task_at(workspace, i);
        if(task == NULL || !task->has_task) continue;
        if(status != NULL) {
            switch(task->state) {
            case SV_HOST_TASK_INPUT:
            case SV_HOST_TASK_APPROVE: ++status->waiting; break;
            case SV_HOST_TASK_RUN: ++status->working; break;
            case SV_HOST_TASK_CHECK: ++status->ready; break;
            case SV_HOST_TASK_IDLE: ++status->idle; break;
            default: break;
            }
        }
        if(face != NULL && face->count < SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_ROWS) {
            sv_dashboard_lvgl_plugin_switcher_face_row_t *row = &face->rows[face->count++];
            row->color_rgb = sv_dashboard_lvgl_task_status_color_rgb(task->state);
            row->focused = task->task_id == focus_task_id;
            snprintf(row->title, sizeof(row->title), "%s", task->title);
        }
    }
}

/* ---- layout ------------------------------------------------------------ */

static bool settled(const sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    return switcher->phase != SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH &&
           (switcher->progress_q16 == 0U || switcher->progress_q16 == Q16_ONE);
}

static void raise_focus(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    const int8_t focus = (int8_t)switcher->view.focus;
    if(switcher->raised_card == focus) return;
    if(switcher->raised_card >= 0) {
        lv_obj_move_to_index(switcher->cards[switcher->raised_card].frame, FIRST_IMAGE_INDEX);
    }
    /* Directly above the ring, whose shadow the opaque card then covers. */
    lv_obj_move_to_index(switcher->cards[focus].frame, lv_obj_get_index(switcher->ring));
    switcher->raised_card = focus;
}

static void place_label(sv_dashboard_lvgl_plugin_switcher_t *switcher, size_t index,
                        const sv_plugin_switcher_card_geometry_t *geometry, bool row)
{
    const sv_plugin_switcher_item_t *item = &switcher->view.items[index];
    lv_obj_t *label = switcher->cards[index].label;
    const bool focused = index == switcher->view.focus;
    const lv_font_t *font = row ?
        (focused ? switcher->config.label_focus : switcher->config.label) :
        (focused ? switcher->config.grid_label_focus : switcher->config.grid_label);
    uint32_t rgb = focused ? SV_DASHBOARD_LVGL_COLOR_TEXT : COLOR_LABEL;
    const bool with_status = row && focused && item->cannot_start;
    if(item->cannot_start && !with_status) rgb = SV_DASHBOARD_LVGL_COLOR_ERROR;
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(rgb), 0);
    const int32_t width = row ? ROW_LABEL_W : GRID_LABEL_W;
    const int32_t center_x = geometry->x + geometry->size / 2;
    const int32_t y = geometry->y + geometry->size + (row ? ROW_LABEL_GAP : GRID_LABEL_GAP);
    if(with_status) {
        /* Name and Can't start share the label line, centred together. */
        const int32_t status_w = text_width(CANNOT_START_TEXT, switcher->config.label);
        int32_t name_w = text_width(item->name, font);
        const int32_t name_max = width - status_w - ROW_STATUS_GAP;
        if(name_w > name_max) name_w = name_max;
        const int32_t left = center_x - (name_w + ROW_STATUS_GAP + status_w) / 2;
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_size(label, name_w, lv_font_get_line_height(font));
        lv_obj_set_pos(label, left, y);
        const int32_t baseline_shift = lv_font_get_line_height(font) -
            lv_font_get_line_height(switcher->config.label);
        lv_obj_set_pos(switcher->status, left + name_w + ROW_STATUS_GAP, y + baseline_shift);
        set_hidden(switcher->status, false);
    } else {
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_size(label, width, lv_font_get_line_height(font));
        lv_obj_set_pos(label, center_x - width / 2, y);
    }
    set_hidden(label, false);
}

static void layout(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    const sv_plugin_switcher_t *view = &switcher->view;
    const bool still = settled(switcher);
    const bool row = still && switcher->progress_q16 == 0U;
    set_hidden(switcher->status, true);
    sv_plugin_switcher_card_geometry_t focus_geometry = {0};
    for(size_t i = 0U; i < SV_PLUGIN_SWITCHER_ITEM_MAX; ++i) {
        sv_dashboard_lvgl_plugin_switcher_card_t *card = &switcher->cards[i];
        sv_plugin_switcher_card_geometry_t geometry = {0};
        if(i < view->count) {
            geometry = sv_plugin_switcher_card_geometry(view, i, switcher->progress_q16);
            if(row) geometry.x += switcher->slide_px;
            if(geometry.x + geometry.size <= 0 || geometry.x >= SCREEN_W) {
                geometry.visible = false;
            }
        }
        if(!geometry.visible) {
            set_hidden(card->frame, true);
            set_hidden(card->label, true);
            continue;
        }
        lv_obj_set_pos(card->frame, geometry.x, geometry.y);
        lv_obj_set_size(card->frame, geometry.size, geometry.size);
        lv_obj_set_size(card->image, geometry.size, geometry.size);
        /* The whole face, scaled to the card; rounding up covers the last pixel. */
        lv_image_set_scale(card->image,
                           (uint32_t)((geometry.size * 256 + SIDE - 1) / SIDE));
        lv_obj_set_style_opa(card->frame, geometry.opa, 0);
        /* The outline dims with the face; the focus ring replaces it. */
        lv_obj_set_style_border_color(card->frame, lv_color_hex(card->dimmed ?
            COLOR_CARD_BORDER_DIM : SV_DASHBOARD_LVGL_COLOR_MARKER_INACTIVE), 0);
        lv_obj_set_style_border_width(card->frame, i == view->focus ? 0 : CARD_BORDER_W, 0);
        set_hidden(card->frame, false);
        if(i == view->focus) focus_geometry = geometry;
        if(still) place_label(switcher, i, &geometry, row);
        else set_hidden(card->label, true);
    }
    raise_focus(switcher);
    if(focus_geometry.visible) {
        const int32_t pad = switcher->progress_q16 < Q16_ONE ? 7 : 5;
        const int32_t radius = switcher->progress_q16 < Q16_ONE / 2 ? 12 : 10;
        lv_obj_set_pos(switcher->ring, focus_geometry.x - pad, focus_geometry.y - pad);
        lv_obj_set_size(switcher->ring, focus_geometry.size + 2 * pad,
                        focus_geometry.size + 2 * pad);
        lv_obj_set_style_radius(switcher->ring, radius + pad - 2, 0);
        set_hidden(switcher->ring, false);
    } else {
        set_hidden(switcher->ring, true);
    }
    const sv_plugin_switcher_scrollbar_t bar = sv_plugin_switcher_scrollbar(view);
    const bool grid = still && switcher->progress_q16 == Q16_ONE;
    if(grid && bar.visible) {
        lv_obj_set_pos(switcher->track, bar.track_x, bar.track_y);
        lv_obj_set_size(switcher->track, bar.track_w, bar.track_h);
        lv_obj_set_pos(switcher->thumb, 0, bar.thumb_y);
        lv_obj_set_size(switcher->thumb, bar.track_w, bar.thumb_h);
        set_hidden(switcher->track, false);
    } else {
        set_hidden(switcher->track, true);
    }
}

/* ---- state ------------------------------------------------------------- */

static void show_root(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    set_hidden(switcher->root, false);
    lv_obj_move_foreground(switcher->root);
}

static int32_t row_step(const sv_plugin_switcher_t *before, const sv_plugin_switcher_t *after)
{
    if(before->count != after->count || before->focus == after->focus) return 0;
    const int32_t count = after->count;
    const int32_t delta = (int32_t)after->focus - before->focus;
    if(count >= 3) {
        const int32_t wrapped = ((delta % count) + count) % count;
        if(wrapped == 1) return 1;
        if(wrapped == count - 1) return -1;
        return 0;
    }
    return delta == 1 || delta == -1 ? delta : 0;
}

void sv_dashboard_lvgl_plugin_switcher_present(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const sv_plugin_switcher_t *model,
    uint32_t now_ms)
{
    if(switcher == NULL || model == NULL || switcher->root == NULL) return;
    const sv_dashboard_lvgl_plugin_switcher_phase_t phase = switcher->phase;
    if(model->mode == SV_PLUGIN_SWITCHER_HIDDEN) {
        if(phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD ||
           phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_PAGE ||
           phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN) {
            return;
        }
        sv_dashboard_lvgl_plugin_switcher_hide(switcher);
        return;
    }
    const bool was_open = phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW ||
                          phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID ||
                          phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH;
    const sv_plugin_switcher_t before = switcher->view;
    switcher->view = *model;
    switcher->settled_first_row = model->first_row;
    const bool grid = model->mode == SV_PLUGIN_SWITCHER_GRID;
    if(!was_open) {
        set_hidden(switcher->page, true);
        switcher->progress_q16 = grid ? Q16_ONE : 0U;
        switcher->slide_px = 0;
        switcher->phase = grid ? SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID :
                                 SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW;
        show_root(switcher);
    } else if(before.mode != model->mode) {
        switcher->slide_px = 0;
        switcher->morph_from_q16 = switcher->progress_q16;
        switcher->morph_to_q16 = grid ? Q16_ONE : 0U;
        /* Fly back from the overview rows that were on screen. */
        if(!grid) switcher->view.first_row = before.first_row;
        if(switcher->config.reduced_motion) {
            switcher->progress_q16 = switcher->morph_to_q16;
            switcher->view.first_row = model->first_row;
            switcher->phase = grid ? SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID :
                                     SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW;
        } else {
            switcher->morph_started_ms = now_ms;
            switcher->phase = SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH;
        }
    } else if(!grid && switcher->phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW) {
        const int32_t step = row_step(&before, model);
        if(step != 0 && !switcher->config.reduced_motion) {
            /* The row slides: cards start where they were before the move. */
            switcher->slide_from_px = switcher->slide_px + step * SV_PLUGIN_SWITCHER_ROW_PITCH;
            switcher->slide_px = switcher->slide_from_px;
            switcher->slide_started_ms = now_ms;
        }
    }
    sync_cards(switcher);
    layout(switcher);
}

void sv_dashboard_lvgl_plugin_switcher_set_status(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const sv_dashboard_lvgl_plugin_switcher_status_t *status)
{
    if(switcher == NULL || status == NULL || switcher->root == NULL) return;
    if(switcher->status_set &&
       memcmp(&switcher->status_values, status, sizeof(*status)) == 0) {
        return;
    }
    switcher->status_values = *status;
    switcher->status_set = true;
    const uint16_t counts[4] = {status->waiting, status->working, status->ready, status->idle};
    char buffer[24];
    for(size_t i = 0U; i < 4U; ++i) {
        snprintf(buffer, sizeof(buffer), "%u %s", (unsigned)counts[i], k_count_words[i]);
        set_text(switcher->count_labels[i], buffer);
    }
    snprintf(buffer, sizeof(buffer), "%u%%", (unsigned)status->battery_percent);
    set_text(switcher->battery, buffer);
    set_hidden(switcher->battery, !status->battery_valid);
    const unsigned minutes = status->clock_minutes % 1440U;
    snprintf(buffer, sizeof(buffer), "%02u:%02u", minutes / 60U, minutes % 60U);
    set_text(switcher->clock, buffer);
    set_hidden(switcher->clock, !status->clock_valid);
}

void sv_dashboard_lvgl_plugin_switcher_hold(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    if(switcher == NULL || !sv_dashboard_lvgl_plugin_switcher_is_visible(switcher)) return;
    sv_dashboard_lvgl_plugin_switcher_settle(switcher);
    switcher->phase = SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HOLD;
}

void sv_dashboard_lvgl_plugin_switcher_show_page(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    const char *name)
{
    if(switcher == NULL || switcher->root == NULL) return;
    set_text(switcher->page_title, name != NULL ? name : "");
    set_hidden(switcher->page, false);
    lv_obj_move_foreground(switcher->page);
    show_root(switcher);
    switcher->phase = SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_PAGE;
}

void sv_dashboard_lvgl_plugin_switcher_hide(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    if(switcher == NULL || switcher->root == NULL) return;
    set_hidden(switcher->root, true);
    set_hidden(switcher->page, true);
    switcher->phase = SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN;
    switcher->view.mode = SV_PLUGIN_SWITCHER_HIDDEN;
    switcher->slide_px = 0;
}

static uint16_t progress_of(uint32_t elapsed_ms, uint32_t duration_ms)
{
    if(elapsed_ms >= duration_ms) return Q16_ONE;
    return sv_plugin_switcher_ease_q16(
        (uint16_t)(((uint64_t)elapsed_ms * Q16_ONE) / duration_ms));
}

bool sv_dashboard_lvgl_plugin_switcher_step(
    sv_dashboard_lvgl_plugin_switcher_t *switcher,
    uint32_t now_ms)
{
    if(switcher == NULL) return false;
    bool running = false;
    bool changed = false;
    if(switcher->phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH) {
        const uint16_t eased = progress_of(now_ms - switcher->morph_started_ms,
                                           SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH_MS);
        const int32_t span = (int32_t)switcher->morph_to_q16 - switcher->morph_from_q16;
        switcher->progress_q16 = (uint16_t)(switcher->morph_from_q16 +
            ((int64_t)span * eased) / Q16_ONE);
        if(eased >= Q16_ONE) {
            switcher->progress_q16 = switcher->morph_to_q16;
            switcher->view.first_row = switcher->settled_first_row;
            switcher->phase = switcher->morph_to_q16 == Q16_ONE ?
                SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID : SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW;
        } else {
            running = true;
        }
        changed = true;
    } else if(switcher->slide_px != 0 &&
              switcher->phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW) {
        const uint16_t eased = progress_of(now_ms - switcher->slide_started_ms,
                                           SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_SLIDE_MS);
        switcher->slide_px = switcher->slide_from_px -
            (int32_t)(((int64_t)switcher->slide_from_px * eased) / Q16_ONE);
        running = switcher->slide_px != 0;
        changed = true;
    }
    if(changed) layout(switcher);
    return running;
}

void sv_dashboard_lvgl_plugin_switcher_settle(sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    if(switcher == NULL) return;
    if(switcher->phase == SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_MORPH) {
        switcher->progress_q16 = switcher->morph_to_q16;
        switcher->view.first_row = switcher->settled_first_row;
        switcher->phase = switcher->morph_to_q16 == Q16_ONE ?
            SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_GRID : SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_ROW;
    }
    switcher->slide_px = 0;
    if(sv_dashboard_lvgl_plugin_switcher_is_visible(switcher)) layout(switcher);
}

sv_dashboard_lvgl_plugin_switcher_phase_t sv_dashboard_lvgl_plugin_switcher_phase(
    const sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    return switcher != NULL ? switcher->phase : SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN;
}

bool sv_dashboard_lvgl_plugin_switcher_is_visible(
    const sv_dashboard_lvgl_plugin_switcher_t *switcher)
{
    return switcher != NULL && switcher->phase != SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_HIDDEN;
}
