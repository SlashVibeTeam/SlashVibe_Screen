#include "plugin_switcher_sim.h"

#include "slashvibe_sim_plugin_previews.h"
#include "src/misc/cache/instance/lv_image_cache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LV_FONT_DECLARE(space_grotesk_400_18);
LV_FONT_DECLARE(space_grotesk_400_24);
LV_FONT_DECLARE(space_grotesk_500_24);
LV_FONT_DECLARE(space_grotesk_700_18);
LV_FONT_DECLARE(space_grotesk_700_24);
LV_FONT_DECLARE(space_grotesk_700_44);

enum {
    FRAME_W = 800,
    FRAME_H = 480,
    THUMB = SV_DASHBOARD_LVGL_PLUGIN_SWITCHER_FACE_SIDE,
    PLUGIN_ID_BASE = 100,
    PAD = 30,
    PREVIEW_W = FRAME_W / 2,
    PREVIEW_H = FRAME_H / 2,
};

/* Sorted by name. Meeting, Music Player, Pomodoro and To-do show their real
 * device screens; the others have no frame yet and show their names. */
static const char *const k_one[] = {"Music Player"};
static const char *const k_four[] = {"Lyrics", "Meeting", "Music Player", "To-do"};
static const char *const k_eight[] = {
    "Calendar", "Lyrics", "Meeting", "Music Player",
    "Pomodoro", "Slashlink", "To-do", "Weather",
};
static const char *const k_twenty[] = {
    "Air quality", "Battery", "Calendar", "Clipboard", "Countdown",
    "Desktop widget", "Inbox", "Lyrics", "Meeting", "Music Player",
    "Notes", "Podcasts", "Pomodoro", "Pull requests", "Slashlink",
    "Timer", "To-do", "Translate", "Weather", "Wiki",
};

static void *alloc_pixels(size_t size)
{
    return malloc(size);
}

static void free_pixels(void *pixels)
{
    free(pixels);
}

static void record(sv_sim_plugin_switcher_t *sim, sv_plugin_switcher_event_t event, uint32_t id)
{
    if(sim->event_count == sizeof(sim->events) / sizeof(sim->events[0])) {
        memmove(sim->events, sim->events + 1, sizeof(sim->events) - sizeof(sim->events[0]));
        --sim->event_count;
    }
    sim->events[sim->event_count++] = (sv_sim_plugin_event_t){event, id};
}

static int plugin_index(const sv_sim_plugin_switcher_t *sim, uint32_t id)
{
    for(size_t i = 0U; i < sim->plugin_count; ++i) {
        if(sim->plugins[i].id == id) return (int)i;
    }
    return -1;
}

static void publish_catalog(sv_sim_plugin_switcher_t *sim, uint32_t now_ms)
{
    if(!++sim->revision) ++sim->revision;
    sv_dashboard_lvgl_plugin_switcher_flow_set_catalog(
        &sim->flow, sim->catalog_valid, sim->revision,
        sim->streaming ? sim->streaming_id : SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID,
        sim->plugins, sim->plugin_count, now_ms);
}

static void stop_stream(sv_sim_plugin_switcher_t *sim)
{
    sim->streaming = false;
    sim->stream_pending = false;
    if(sim->stream != NULL) lv_obj_add_flag(sim->stream, LV_OBJ_FLAG_HIDDEN);
}

/* ---- simulated host ---------------------------------------------------- */

static void send_event(sv_plugin_switcher_event_t event, uint32_t revision, uint32_t id,
                       void *context)
{
    (void)revision;
    sv_sim_plugin_switcher_t *sim = context;
    record(sim, event, id);
    switch(event) {
    case SV_PLUGIN_SWITCHER_EVENT_OPENED:
        /* Screen left streaming; the host stops sending frames. */
        stop_stream(sim);
        break;
    case SV_PLUGIN_SWITCHER_EVENT_CLOSED:
    case SV_PLUGIN_SWITCHER_EVENT_SELECTED: {
        const int index = plugin_index(sim, id);
        if(index >= 0 && !sim->plugins[index].cannot_start && sim->host_streams) {
            sim->stream_pending = true;
            sim->stream_pending_id = id;
            sim->stream_due_ms = sim->now_ms + SV_SIM_PLUGIN_STREAM_DELAY_MS;
        } else if(event == SV_PLUGIN_SWITCHER_EVENT_SELECTED) {
            stop_stream(sim);
        }
        break;
    }
    default:
        break;
    }
}

static void show_session_list(void *context)
{
    sv_sim_plugin_switcher_t *sim = context;
    sim->session_list_requested = true;
}

/* ---- plugin frames ----------------------------------------------------- */

static const sv_sim_plugin_preview_t *preview_of(const char *name)
{
    for(size_t i = 0U; i < sv_sim_plugin_preview_count; ++i) {
        if(strcmp(sv_sim_plugin_previews[i].name, name) == 0) return &sv_sim_plugin_previews[i];
    }
    return NULL;
}

/* Decodes the plugin's 400 x 240 preview and doubles it into the 800 x 480
 * frame. Returns false for a plugin without a preview. */
static bool render_preview(sv_sim_plugin_switcher_t *sim, const sv_sim_plugin_preview_t *preview)
{
    if(preview == NULL || sim->preview_pixels == NULL || sim->stream_pixels == NULL) return false;
    lv_image_dsc_t jpeg = {
        .header = {
            .magic = LV_IMAGE_HEADER_MAGIC,
            .cf = LV_COLOR_FORMAT_RAW,
            .w = PREVIEW_W,
            .h = PREVIEW_H,
        },
        .data = preview->jpeg,
        .data_size = (uint32_t)preview->size,
    };
    lv_canvas_set_draw_buf(sim->canvas, &sim->preview_buffer);
    lv_layer_t layer;
    lv_canvas_init_layer(sim->canvas, &layer);
    lv_draw_image_dsc_t image;
    lv_draw_image_dsc_init(&image);
    image.src = &jpeg;
    const lv_area_t area = {0, 0, PREVIEW_W - 1, PREVIEW_H - 1};
    lv_draw_image(&layer, &image, &area);
    lv_canvas_finish_layer(sim->canvas, &layer);
    lv_image_cache_drop(&jpeg);
    const uint32_t from_stride = sim->preview_buffer.header.stride;
    const uint32_t to_stride = sim->stream_buffer.header.stride;
    for(uint32_t y = 0U; y < FRAME_H; ++y) {
        const uint16_t *from = (const uint16_t *)(sim->preview_pixels + (y / 2U) * from_stride);
        uint16_t *to = (uint16_t *)(sim->stream_pixels + y * to_stride);
        for(uint32_t x = 0U; x < FRAME_W; ++x) to[x] = from[x / 2U];
    }
    return true;
}

/* A plugin without a preview streams its name, so the page is not blank. */
static void render_name(sv_sim_plugin_switcher_t *sim, const char *name)
{
    lv_canvas_set_draw_buf(sim->canvas, &sim->stream_buffer);
    lv_layer_t layer;
    lv_canvas_init_layer(sim->canvas, &layer);
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_color_hex(0x000000);
    const lv_area_t all = {0, 0, FRAME_W - 1, FRAME_H - 1};
    lv_draw_rect(&layer, &rect, &all);
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.text = name;
    label.font = &space_grotesk_700_44;
    label.color = lv_color_hex(0xFCFCFB);
    const lv_area_t area = {PAD, PAD, FRAME_W - PAD, FRAME_H - PAD};
    lv_draw_label(&layer, &label, &area);
    lv_canvas_finish_layer(sim->canvas, &layer);
}

static bool render_frame(sv_sim_plugin_switcher_t *sim, const char *name)
{
    if(sim->stream_pixels == NULL) return false;
    const bool real = render_preview(sim, preview_of(name));
    if(!real) render_name(sim, name);
    lv_image_cache_drop(&sim->stream_buffer);
    return real;
}

/* As the host does: the left 480 x 480 of the frame, box-scaled to 224. */
static void make_thumbnail(const sv_sim_plugin_switcher_t *sim, uint8_t *thumbnail)
{
    const uint32_t stride = sim->stream_buffer.header.stride;
    for(uint32_t y = 0U; y < THUMB; ++y) {
        for(uint32_t x = 0U; x < THUMB; ++x) {
            const uint32_t x0 = x * FRAME_H / THUMB, x1 = (x + 1U) * FRAME_H / THUMB;
            const uint32_t y0 = y * FRAME_H / THUMB, y1 = (y + 1U) * FRAME_H / THUMB;
            uint32_t r = 0U, g = 0U, b = 0U, n = 0U;
            for(uint32_t sy = y0; sy < y1; ++sy) {
                const uint8_t *row = sim->stream_pixels + sy * stride;
                for(uint32_t sx = x0; sx < x1; ++sx) {
                    const uint16_t p = (uint16_t)(row[sx * 2U] | (row[sx * 2U + 1U] << 8));
                    r += p >> 11;
                    g += (p >> 5) & 0x3FU;
                    b += p & 0x1FU;
                    ++n;
                }
            }
            const uint16_t p = (uint16_t)(((r / n) << 11) | ((g / n) << 5) | (b / n));
            thumbnail[(y * THUMB + x) * 2U] = (uint8_t)p;
            thumbnail[(y * THUMB + x) * 2U + 1U] = (uint8_t)(p >> 8);
        }
    }
}

static bool face_source(uint32_t id, uint32_t *inout_serial, uint8_t *dst, size_t stride,
                        void *context)
{
    sv_sim_plugin_switcher_t *sim = context;
    const int index = plugin_index(sim, id);
    if(index < 0 || sim->thumbnails[index] == NULL || sim->serials[index] == 0U ||
       sim->serials[index] == *inout_serial) {
        return false;
    }
    for(uint32_t y = 0U; y < THUMB; ++y) {
        memcpy(dst + y * stride, sim->thumbnails[index] + y * THUMB * 2U, THUMB * 2U);
    }
    *inout_serial = sim->serials[index];
    return true;
}

static void start_stream(sv_sim_plugin_switcher_t *sim, uint32_t id)
{
    const int index = plugin_index(sim, id);
    if(index < 0 || sim->stream_pixels == NULL) return;
    (void)render_frame(sim, sim->plugins[index].name);
    sim->streaming = true;
    sim->streaming_id = id;
    lv_obj_clear_flag(sim->stream, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(sim->stream);
    lv_obj_invalidate(sim->stream);
    /* As cancel_input does on a device when streaming takes the panel. */
    sv_dashboard_lvgl_plugin_switcher_flow_stream_started(&sim->flow);
    publish_catalog(sim, sim->now_ms);
}

/* ---- public ------------------------------------------------------------ */

bool sv_sim_plugin_switcher_create(sv_sim_plugin_switcher_t *sim,
                                   lv_obj_t *parent,
                                   bool reduced_motion)
{
    if(sim == NULL || parent == NULL) return false;
    memset(sim, 0, sizeof(*sim));
    sim->host_streams = true;
    sim->stream = lv_image_create(parent);
    sim->canvas = lv_canvas_create(parent);
    if(sim->stream == NULL || sim->canvas == NULL) return false;
    lv_obj_add_flag(sim->canvas, LV_OBJ_FLAG_HIDDEN);
    const uint32_t stride = lv_draw_buf_width_to_stride(FRAME_W, LV_COLOR_FORMAT_RGB565);
    sim->stream_pixels = calloc(1U, (size_t)stride * FRAME_H);
    if(sim->stream_pixels == NULL ||
       lv_draw_buf_init(&sim->stream_buffer, FRAME_W, FRAME_H, LV_COLOR_FORMAT_RGB565, stride,
                        sim->stream_pixels, stride * FRAME_H) != LV_RESULT_OK) {
        return false;
    }
    const uint32_t preview_stride =
        lv_draw_buf_width_to_stride(PREVIEW_W, LV_COLOR_FORMAT_RGB565);
    sim->preview_pixels = calloc(1U, (size_t)preview_stride * PREVIEW_H);
    if(sim->preview_pixels == NULL ||
       lv_draw_buf_init(&sim->preview_buffer, PREVIEW_W, PREVIEW_H, LV_COLOR_FORMAT_RGB565,
                        preview_stride, sim->preview_pixels,
                        preview_stride * PREVIEW_H) != LV_RESULT_OK) {
        return false;
    }
    lv_image_set_src(sim->stream, &sim->stream_buffer);
    lv_obj_set_pos(sim->stream, 0, 0);
    lv_obj_add_flag(sim->stream, LV_OBJ_FLAG_HIDDEN);
    const sv_dashboard_lvgl_plugin_switcher_config_t config = {
        .bar = &space_grotesk_400_24,
        .bar_strong = &space_grotesk_500_24,
        .label = &space_grotesk_400_24,
        .label_focus = &space_grotesk_700_24,
        .grid_label = &space_grotesk_400_18,
        .grid_label_focus = &space_grotesk_700_18,
        .face_title = &space_grotesk_400_18,
        .face_name = &space_grotesk_700_24,
        .page_title = &space_grotesk_700_44,
        .page_caption = &space_grotesk_400_24,
        .reduced_motion = reduced_motion,
        .alloc_pixels = alloc_pixels,
        .free_pixels = free_pixels,
    };
    const sv_dashboard_lvgl_plugin_switcher_flow_ops_t ops = {
        .send_event = send_event,
        .show_session_list = show_session_list,
        .context = sim,
    };
    return sv_dashboard_lvgl_plugin_switcher_flow_create(&sim->flow, parent, &config, &ops);
}

void sv_sim_plugin_switcher_set_plugins(sv_sim_plugin_switcher_t *sim,
                                        sv_sim_plugin_set_t set,
                                        uint32_t now_ms)
{
    if(sim == NULL) return;
    const char *const *names = NULL;
    size_t count = 0U;
    switch(set) {
    case SV_SIM_PLUGIN_SET_ONE: names = k_one; count = 1U; break;
    case SV_SIM_PLUGIN_SET_FOUR: names = k_four; count = 4U; break;
    case SV_SIM_PLUGIN_SET_EIGHT: names = k_eight; count = 8U; break;
    case SV_SIM_PLUGIN_SET_TWENTY: names = k_twenty; count = 20U; break;
    case SV_SIM_PLUGIN_SET_NONE:
    default: break;
    }
    stop_stream(sim);
    memset(sim->plugins, 0, sizeof(sim->plugins));
    sim->plugin_count = count;
    sim->catalog_valid = set != SV_SIM_PLUGIN_SET_NONE;
    for(size_t i = 0U; i < count; ++i) {
        sv_plugin_switcher_item_t *item = &sim->plugins[i];
        item->id = PLUGIN_ID_BASE + (uint32_t)i;
        snprintf(item->name, sizeof(item->name), "%s", names[i]);
        item->cannot_start = strcmp(names[i], "Lyrics") == 0;
        if(item->cannot_start) {
            /* A plugin that does not run has no frame to send. */
            sim->serials[i] = 0U;
            continue;
        }
        if(sim->thumbnails[i] == NULL) sim->thumbnails[i] = malloc(THUMB * THUMB * 2U);
        if(sim->thumbnails[i] == NULL || !render_frame(sim, names[i])) {
            /* No frame yet: the card shows the plugin name. */
            sim->serials[i] = 0U;
            continue;
        }
        make_thumbnail(sim, sim->thumbnails[i]);
        sim->serials[i] += 1U;
    }
    sim->now_ms = now_ms;
    publish_catalog(sim, now_ms);
}

void sv_sim_plugin_switcher_remove(sv_sim_plugin_switcher_t *sim, uint32_t id, uint32_t now_ms)
{
    const int index = sim != NULL ? plugin_index(sim, id) : -1;
    if(index < 0) return;
    memmove(&sim->plugins[index], &sim->plugins[index + 1],
            (sim->plugin_count - (size_t)index - 1U) * sizeof(sim->plugins[0]));
    uint8_t *thumbnail = sim->thumbnails[index];
    memmove(&sim->thumbnails[index], &sim->thumbnails[index + 1],
            (sim->plugin_count - (size_t)index - 1U) * sizeof(sim->thumbnails[0]));
    memmove(&sim->serials[index], &sim->serials[index + 1],
            (sim->plugin_count - (size_t)index - 1U) * sizeof(sim->serials[0]));
    --sim->plugin_count;
    sim->thumbnails[sim->plugin_count] = thumbnail;
    sim->serials[sim->plugin_count] = 0U;
    memset(&sim->plugins[sim->plugin_count], 0, sizeof(sim->plugins[0]));
    if(sim->streaming && sim->streaming_id == id) stop_stream(sim);
    publish_catalog(sim, now_ms);
}

bool sv_sim_plugin_switcher_input(sv_sim_plugin_switcher_t *sim,
                                  sv_plugin_switcher_input_t input,
                                  uint32_t now_ms)
{
    if(sim == NULL) return false;
    sim->now_ms = now_ms;
    sv_dashboard_lvgl_plugin_switcher_flow_t *flow = &sim->flow;
    if(sv_dashboard_lvgl_plugin_switcher_flow_is_open(flow)) {
        return sv_dashboard_lvgl_plugin_switcher_flow_handle(flow, input, now_ms);
    }
    if(input != SV_PLUGIN_SWITCHER_INPUT_KEY4) {
        /* A streamed plugin or a Can't start page keeps the keys. */
        return sim->streaming || sv_dashboard_lvgl_plugin_switcher_flow_covers_screen(flow);
    }
    const uint32_t origin =
        sv_dashboard_lvgl_plugin_switcher_flow_current_page(flow, sim->streaming);
    if(!sv_dashboard_lvgl_plugin_switcher_flow_open(flow, origin, now_ms)) return false;
    /* On a device the Screen leaves streaming locally here. */
    if(sim->streaming && sim->stream != NULL) lv_obj_add_flag(sim->stream, LV_OBJ_FLAG_HIDDEN);
    sv_dashboard_lvgl_plugin_switcher_flow_refresh_faces(flow, face_source, sim);
    return true;
}

void sv_sim_plugin_switcher_tick(sv_sim_plugin_switcher_t *sim,
                                 const sv_app_workspace_t *workspace,
                                 uint64_t focus_task_id,
                                 uint32_t now_ms)
{
    if(sim == NULL) return;
    sim->now_ms = now_ms;
    if(sim->stream_pending && (int32_t)(now_ms - sim->stream_due_ms) >= 0) {
        sim->stream_pending = false;
        start_stream(sim, sim->stream_pending_id);
    }
    sv_dashboard_lvgl_plugin_switcher_status_t status = {
        .battery_valid = true,
        .battery_percent = 82U,
        .clock_valid = true,
        .clock_minutes = 14U * 60U + 30U,
    };
    sv_dashboard_lvgl_plugin_switcher_agent_face_t face;
    sv_dashboard_lvgl_plugin_switcher_describe_workspace(workspace, focus_task_id, &status,
                                                         &face);
    sv_dashboard_lvgl_plugin_switcher_flow_set_status(&sim->flow, &status, &face);
    sv_dashboard_lvgl_plugin_switcher_flow_refresh_faces(&sim->flow, face_source, sim);
    (void)sv_dashboard_lvgl_plugin_switcher_flow_tick(&sim->flow, now_ms);
}

uint32_t sv_sim_plugin_switcher_id_of(const sv_sim_plugin_switcher_t *sim, const char *name)
{
    for(size_t i = 0U; sim != NULL && i < sim->plugin_count; ++i) {
        if(strcmp(sim->plugins[i].name, name) == 0) return sim->plugins[i].id;
    }
    return SV_PLUGIN_SWITCHER_AGENT_MONITOR_ID;
}

bool sv_sim_plugin_switcher_last_event(const sv_sim_plugin_switcher_t *sim,
                                       sv_plugin_switcher_event_t event,
                                       uint32_t id)
{
    if(sim == NULL || sim->event_count == 0U) return false;
    const sv_sim_plugin_event_t *last = &sim->events[sim->event_count - 1U];
    return last->event == event && last->id == id;
}

void sv_sim_plugin_switcher_destroy(sv_sim_plugin_switcher_t *sim)
{
    if(sim == NULL) return;
    sv_dashboard_lvgl_plugin_switcher_destroy(&sim->flow.view);
    for(size_t i = 0U; i < SV_PLUGIN_SWITCHER_PLUGIN_MAX; ++i) free(sim->thumbnails[i]);
    free(sim->stream_pixels);
    free(sim->preview_pixels);
    memset(sim, 0, sizeof(*sim));
}
