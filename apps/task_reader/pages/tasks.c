#include "tasks.h"

#include <inttypes.h>
#include <stdio.h>
#include "sv_hostlink_tasks.h"
#include "slashvibe_ui_fonts.h"

static lv_obj_t *label;
static sv_host_task_window_t window;
static uint64_t drawn_version;
static bool showing_snapshot;
static uint32_t last_poll_ms;

bool task_reader_refresh(void)
{
    if(label == NULL) return false;
    sv_host_tasks_result_t result = sv_hostlink_tasks_read_window(&window);
    if(result == SV_HOST_TASKS_NO_SNAPSHOT) {
        if(showing_snapshot) lv_label_set_text(label, "Waiting for tasks");
        showing_snapshot = false;
        return true;
    }
    if(result != SV_HOST_TASKS_OK) return false;
    if(showing_snapshot && drawn_version == window.version) return true;

    char text[160];
    if(window.count > 0) {
        snprintf(text, sizeof(text), "Version %" PRIu64 "  |  %u tasks\n%" PRIu64 "  %s",
                 window.version, (unsigned)window.count, window.tasks[0].task_id, window.tasks[0].title);
    } else {
        snprintf(text, sizeof(text), "Version %" PRIu64 "  |  No tasks", window.version);
    }
    lv_label_set_text(label, text);
    drawn_version = window.version;
    showing_snapshot = true;
    return true;
}

bool task_reader_create(lv_obj_t *parent)
{
    label = lv_label_create(parent);
    if(label == NULL) return false;
    lv_obj_set_style_text_color(label, lv_color_hex(0xffffff), 0);
    lv_label_set_text(label, "Waiting for tasks");
    lv_obj_set_style_text_font(label, sv_ui_font_with_cjk_fallback(LV_FONT_DEFAULT), 0);
    lv_obj_center(label);
    showing_snapshot = false;
    return true;
}

void task_reader_update(bool fade_active, bool overlay_allowed)
{
    (void)overlay_allowed;
    if(fade_active || lv_tick_elaps(last_poll_ms) < 250U) return;
    last_poll_ms = lv_tick_get();
    (void)task_reader_refresh();
}
