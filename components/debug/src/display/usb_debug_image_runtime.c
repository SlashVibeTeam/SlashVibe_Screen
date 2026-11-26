#include "usb_debug_image_runtime.h"

#include <stdatomic.h>
#include <string.h>

#include "bsp/display.h"
#include "esp_heap_caps.h"
#include "lvgl.h"
#include "esp_lv_adapter_ui.h"

#include "display_lifecycle.h"
#include "display_lifecycle_phase_rules.h"
#include "usb_debug_image_session.h"
#include "slashvibe_hostlink_protocol.h"

#define DISPLAY_LOCK_TIMEOUT_MS 1000

static usb_debug_image_session_t s_session;
static uint8_t *s_receive_pixels;
static uint8_t *s_display_pixels;
static lv_obj_t *s_overlay;
static lv_image_dsc_t s_images[2];
static unsigned s_active_image;
static atomic_bool s_visible;

/* The receiving transaction is managed by the CDC owner; the sealed pixels will not be reclaimed until the UI operation is completed. */
typedef enum { IMAGE_COMMIT, IMAGE_CLEAR } image_operation_t;
static struct {
    image_operation_t operation;
    uint8_t *pixels;
    usb_debug_image_session_t session;
    esp_err_t result;
} s_job;
static bool s_job_pending, s_abort_pending;
static atomic_bool s_job_done;
static bool reconcile_job(void);

static bool display_phase_allows_debug_image(void)
{
    return display_lifecycle_phase_allows_debug_image(display_lifecycle_phase());
}

static void discard_receive_buffer(void)
{
    if(s_receive_pixels != NULL) heap_caps_free(s_receive_pixels);
    s_receive_pixels = NULL;
    usb_debug_image_session_reset(&s_session);
}

bool usb_debug_image_runtime_begin(size_t byte_count, uint32_t expected_crc)
{
    if(!reconcile_job() || !display_phase_allows_debug_image()) return false;
    discard_receive_buffer();
    if(!usb_debug_image_session_begin(&s_session, byte_count, expected_crc)) return false;
    s_receive_pixels = heap_caps_malloc(byte_count, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(s_receive_pixels != NULL) return true;
    usb_debug_image_session_reset(&s_session);
    return false;
}

bool usb_debug_image_runtime_write(size_t offset, const uint8_t *data, size_t length)
{
    if(!reconcile_job() || data == NULL || s_receive_pixels == NULL ||
       !usb_debug_image_session_accept(&s_session, offset, length)) return false;
    memcpy(s_receive_pixels + offset, data, length);
    return true;
}

static esp_err_t commit_on_ui(void)
{
    if(bsp_display_lock(DISPLAY_LOCK_TIMEOUT_MS) != ESP_OK) return ESP_FAIL;
    if(!display_phase_allows_debug_image()) {
        bsp_display_unlock();
        return ESP_FAIL;
    }

    const unsigned replacement_image = s_overlay == NULL ? s_active_image : s_active_image ^ 1U;
    s_images[replacement_image] = (lv_image_dsc_t) {
        .header = {
            .magic = LV_IMAGE_HEADER_MAGIC,
            .cf = LV_COLOR_FORMAT_RGB565,
            .flags = 0,
            .w = USB_DEBUG_IMAGE_WIDTH,
            .h = USB_DEBUG_IMAGE_HEIGHT,
            .stride = USB_DEBUG_IMAGE_WIDTH * USB_DEBUG_IMAGE_BYTES_PER_PIXEL,
            .reserved_2 = 0,
        },
        .data_size = USB_DEBUG_IMAGE_BYTE_COUNT,
        .data = s_job.pixels,
        .reserved = NULL,
    };
    lv_obj_t *replacement_overlay = lv_image_create(lv_layer_top());
    if(replacement_overlay == NULL) {
        bsp_display_unlock();
        return ESP_FAIL;
    }
    lv_obj_remove_style_all(replacement_overlay);
    lv_obj_set_pos(replacement_overlay, 0, 0);
    lv_obj_set_size(replacement_overlay, USB_DEBUG_IMAGE_WIDTH, USB_DEBUG_IMAGE_HEIGHT);
    lv_obj_clear_flag(replacement_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(replacement_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(replacement_overlay, &s_images[replacement_image]);
    lv_obj_move_foreground(replacement_overlay);

    lv_obj_t *old_overlay = s_overlay;
    uint8_t *old_display_pixels = s_display_pixels;
    s_overlay = replacement_overlay;
    s_display_pixels = s_job.pixels;
    s_job.pixels = NULL;
    s_active_image = replacement_image;
    if(old_overlay != NULL && lv_obj_is_valid(old_overlay)) lv_obj_delete(old_overlay);
    if(old_display_pixels != NULL) heap_caps_free(old_display_pixels);
    lv_refr_now(lv_display_get_default());
    atomic_store_explicit(&s_visible, true, memory_order_release);
    bsp_display_unlock();
    return ESP_OK;
}

static esp_err_t clear_on_ui(void)
{
    if(bsp_display_lock(DISPLAY_LOCK_TIMEOUT_MS) != ESP_OK) return ESP_FAIL;
    if(s_overlay != NULL && lv_obj_is_valid(s_overlay)) lv_obj_delete(s_overlay);
    s_overlay = NULL;
    if(s_display_pixels != NULL) heap_caps_free(s_display_pixels);
    s_display_pixels = NULL;
    memset(s_images, 0, sizeof(s_images));
    lv_refr_now(lv_display_get_default());
    atomic_store_explicit(&s_visible, false, memory_order_release);
    bsp_display_unlock();
    return ESP_OK;
}

static esp_err_t perform_on_ui(const void *unused)
{
    (void)unused;
    esp_err_t result = s_job.operation == IMAGE_COMMIT ? commit_on_ui() : clear_on_ui();
    s_job.result = result;
    atomic_store_explicit(&s_job_done, true, memory_order_release);
    return result;
}

static bool reconcile_job(void)
{
    if(!s_job_pending) return true;
    if(!atomic_load_explicit(&s_job_done, memory_order_acquire)) return false;
    if(s_job.operation == IMAGE_COMMIT && s_job.pixels != NULL) {
        s_receive_pixels = s_job.pixels;
        s_session = s_job.session;
        s_job.pixels = NULL;
    }
    if(s_abort_pending || (s_job.operation == IMAGE_CLEAR && s_job.result == ESP_OK))
        discard_receive_buffer();
    s_abort_pending = false;
    s_job_pending = false;
    return true;
}

static bool run_operation(void)
{
    esp_lv_adapter_ui_result_t outcome = {0};
    s_job_pending = true;
    atomic_store_explicit(&s_job_done, false, memory_order_release);
    esp_err_t result = esp_lv_adapter_execute_ui(perform_on_ui, NULL, 0,
                                                 DISPLAY_LOCK_TIMEOUT_MS, &outcome);
    if(!outcome.pending && !atomic_load_explicit(&s_job_done, memory_order_acquire)) {
        /* Not executed (slot busy/pending timeout/adapter not ready). Retain the received data according to the original failure behavior. */
        s_job.result = result;
        atomic_store_explicit(&s_job_done, true, memory_order_release);
    }
    (void)reconcile_job();
    return result == ESP_OK;
}

bool usb_debug_image_runtime_commit(void)
{
    if(!reconcile_job() || !display_phase_allows_debug_image() || s_receive_pixels == NULL ||
       !usb_debug_image_session_can_commit(&s_session) ||
       slashvibe_hostlink_crc32_reflected(s_receive_pixels, USB_DEBUG_IMAGE_BYTE_COUNT) != s_session.expected_crc)
        return false;
    s_job.operation = IMAGE_COMMIT;
    s_job.pixels = s_receive_pixels;
    s_job.session = s_session;
    s_receive_pixels = NULL;
    usb_debug_image_session_reset(&s_session);
    return run_operation();
}

void usb_debug_image_runtime_abort(void)
{
    if(!reconcile_job()) s_abort_pending = true;
    discard_receive_buffer();
}

bool usb_debug_image_runtime_clear(void)
{
    if(!reconcile_job()) return false;
    if(!usb_debug_image_runtime_is_visible()) {
        discard_receive_buffer();
        return true;
    }
    s_job.operation = IMAGE_CLEAR;
    s_job.pixels = NULL;
    return run_operation();
}

bool usb_debug_image_runtime_release_for_ota(void)
{
    return usb_debug_image_runtime_clear();
}

bool usb_debug_image_runtime_is_visible(void)
{
    return atomic_load_explicit(&s_visible, memory_order_acquire);
}

void usb_debug_image_runtime_status(bool *receiving, bool *visible, size_t *written)
{
    (void)reconcile_job();
    if(receiving != NULL) *receiving = s_session.active;
    if(visible != NULL) *visible = usb_debug_image_runtime_is_visible();
    if(written != NULL) *written = s_session.written;
}
