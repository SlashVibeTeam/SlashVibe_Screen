#include "checks.h"
#include "deadline.h"
#include "bsp/display_native.h"
#include "display_lifecycle.h"
#include "esp_lv_adapter.h"
#include "esp_lv_adapter_ui.h"
#include "esp_heap_caps.h"
#include <stdatomic.h>

/* The working caller is read serially; the result is released after the UI is cleaned up, and the caller pointer is not saved. */
static sv_smoke_result_t completed;
static atomic_bool done;
static bool pending;
static const struct { unsigned x, y; uint32_t rgb; uint16_t rgb565; } marks[] = {
    {1, 1, 0xff0000, 0xf800}, {5, 2, 0x00ff00, 0x07e0},
    {2, 6, 0x0000ff, 0x001f}, {6, 5, 0xffffff, 0xffff},
};

static uint16_t pixel(const uint8_t *data, const esp_lv_adapter_frame_snapshot_info_t *info,
                       unsigned x, unsigned y)
{
    unsigned px = x, py = y;
    switch(info->rotation) {
    case ESP_LV_ADAPTER_ROTATE_90: px = info->physical_width - 1 - y; py = x; break;
    case ESP_LV_ADAPTER_ROTATE_180: px = info->physical_width - 1 - x; py = info->physical_height - 1 - y; break;
    case ESP_LV_ADAPTER_ROTATE_270: px = y; py = info->physical_height - 1 - x; break;
    default: break;
    }
    size_t offset = ((size_t)py * info->physical_width + px) * 2;
    return (uint16_t)data[offset] | (uint16_t)data[offset + 1] << 8;
}

static bool snapshot_layout(const esp_lv_adapter_frame_snapshot_info_t *info, unsigned w, unsigned h)
{
    if(info->bytes_per_pixel != 2 || info->data_size != (uint64_t)info->physical_width * info->physical_height * 2 ||
       info->data_size > 4 * 1024 * 1024 || info->logical_width != w || info->logical_height != h) return false;
    switch(info->rotation) {
    case ESP_LV_ADAPTER_ROTATE_0:
    case ESP_LV_ADAPTER_ROTATE_180: return info->physical_width == w && info->physical_height == h;
    case ESP_LV_ADAPTER_ROTATE_90:
    case ESP_LV_ADAPTER_ROTATE_270: return info->physical_width == h && info->physical_height == w;
    default: return false;
    }
}

static lv_obj_t *rectangle(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *object = lv_obj_create(parent);
    if(!object) return NULL;
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    return object;
}

static esp_err_t display_on_ui(const void *argument)
{
    int64_t deadline = *(const int64_t *)argument;
    sv_smoke_result_t report = {.expected_count = 5};
    lv_display_t *display = lv_display_get_default();
    lv_obj_t *overlay = NULL;
    uint8_t *pixels = NULL;
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if(!display || display_lifecycle_phase() != DISPLAY_LIFECYCLE_PHASE_NORMAL ||
       display_lifecycle_animation_paused() || bsp_display_brightness_get() <= 0) goto finish;
    unsigned w = lv_display_get_horizontal_resolution(display), h = lv_display_get_vertical_resolution(display);
    if(w < 64 || h < 64) { result = ESP_ERR_NOT_SUPPORTED; goto finish; }
    if(!sv_smoke_remaining_ms(deadline)) { result = ESP_ERR_TIMEOUT; goto finish; }
    esp_lv_adapter_frame_snapshot_info_t info;
    result = esp_lv_adapter_get_frame_snapshot_info(display, &info);
    if(result != ESP_OK) goto finish;
    if(!snapshot_layout(&info, w, h)) { result = ESP_ERR_NOT_SUPPORTED; goto finish; }
    pixels = heap_caps_malloc(info.data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!pixels) { result = ESP_ERR_NO_MEM; goto finish; }
    overlay = rectangle(lv_display_get_layer_top(display), 0, 0, w, h, 0);
    if(!overlay) { result = ESP_ERR_NO_MEM; goto finish; }
    for(unsigned i = 0; i < 4; ++i) {
        int x = w * marks[i].x / 8, y = h * marks[i].y / 8;
        if(!rectangle(overlay, x - (int)w / 32, y - (int)h / 40, w / 16, h / 20, marks[i].rgb)) {
            result = ESP_ERR_NO_MEM; goto finish;
        }
    }
    result = esp_lv_adapter_display_capture_presentation_fence(display, &report.display_fence);
    if(result != ESP_OK) goto finish;
    lv_obj_invalidate(overlay);
    lv_refr_now(display);
    result = esp_lv_adapter_display_capture_presentation_fence(display, &report.display_submission);
    if(result != ESP_OK) goto finish;
    if(report.display_submission <= report.display_fence) { result = ESP_FAIL; goto finish; }
    uint32_t wait_ms = sv_smoke_remaining_ms(deadline);
    if(!wait_ms) { result = ESP_ERR_TIMEOUT; goto finish; }
    /* The same 200 ms limit as the existing wake-up presentation wait. */
    if(wait_ms > 200) wait_ms = 200;
    result = esp_lv_adapter_display_wait_presentation_after(display, report.display_fence, wait_ms);
    if(result != ESP_OK) goto finish;
    size_t capacity = info.data_size;
    result = esp_lv_adapter_copy_frame_snapshot(display, pixels, capacity, &info);
    if(result != ESP_OK) goto finish;
    if(!snapshot_layout(&info, w, h) || info.data_size != capacity) { result = ESP_FAIL; goto finish; }
    for(unsigned i = 0; i < 5; ++i) {
        unsigned x = i == 4 ? w / 2 : w * marks[i].x / 8;
        unsigned y = i == 4 ? h / 2 : h * marks[i].y / 8;
        uint16_t expected = i == 4 ? 0 : marks[i].rgb565;
        if(pixel(pixels, &info, x, y) != expected) { result = ESP_FAIL; goto finish; }
        ++report.count;
    }
    if(display_lifecycle_phase() != DISPLAY_LIFECYCLE_PHASE_NORMAL || display_lifecycle_animation_paused())
        result = ESP_ERR_INVALID_STATE;
    else if(!sv_smoke_remaining_ms(deadline)) result = ESP_ERR_TIMEOUT;
finish:
    if(overlay) lv_obj_delete(overlay); /* The original application objects remain unchanged, and the interface will be restored during the next refresh. */
    if(pixels) heap_caps_free(pixels);
    completed = report;
    atomic_store_explicit(&done, true, memory_order_release);
    return result;
}

esp_err_t sv_smoke_display_check(int64_t deadline_us, sv_smoke_result_t *out)
{
    *out = (sv_smoke_result_t){.expected_count = 5};
    if(pending && !atomic_load_explicit(&done, memory_order_acquire)) return ESP_ERR_NOT_FINISHED;
    uint32_t wait = sv_smoke_remaining_ms(deadline_us);
    if(!wait) return ESP_ERR_TIMEOUT;
    atomic_store_explicit(&done, false, memory_order_release);
    esp_lv_adapter_ui_result_t outcome = {0};
    esp_err_t result = esp_lv_adapter_execute_ui(display_on_ui, &deadline_us, sizeof(deadline_us), wait, &outcome);
    pending = outcome.pending;
    if(outcome.started && !outcome.pending) *out = completed;
    return result;
}

bool sv_smoke_display_pending(void)
{
    return pending && !atomic_load_explicit(&done, memory_order_acquire);
}
