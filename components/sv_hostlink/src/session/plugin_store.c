#include "plugin_store.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "plugin_switcher_frame.h"

#include <string.h>

#define PLUGIN_STORE_LOCK_MS 20U
#define PLUGIN_STORE_MINUTE_MS 60000U

typedef struct {
    uint32_t id;
    uint32_t serial;
    uint8_t *pixels;
} plugin_thumbnail_t;

static const char *TAG = "plugin_store";
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_storage;
static bool s_valid;
static sv_plugin_store_key_t s_key;
static slashvibe_hostlink_plugin_catalog_t s_catalog;
static uint32_t s_catalog_received_ms;
static plugin_thumbnail_t s_thumbnails[SLASHVIBE_HOSTLINK_PLUGIN_MAX];
/* Owned by the CDC reader between fragments; swapped in on completion. */
static uint8_t *s_assembly_pixels;
static slashvibe_plugin_thumbnail_assembly_t s_assembly;

static bool same_key(sv_plugin_store_key_t a, sv_plugin_store_key_t b)
{
    return a.session_id == b.session_id && a.generation == b.generation;
}

static uint8_t *allocate_pixels(void)
{
    return heap_caps_malloc(SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_BYTES,
                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static bool listed(uint32_t id)
{
    for(uint8_t i = 0U; i < s_catalog.count; ++i) {
        if(s_catalog.plugins[i].id == id) return true;
    }
    return false;
}

bool sv_plugin_store_init(void)
{
    if(s_lock == NULL) s_lock = xSemaphoreCreateMutexStatic(&s_lock_storage);
    return s_lock != NULL;
}

static bool take(void)
{
    return s_lock != NULL &&
           xSemaphoreTake(s_lock, pdMS_TO_TICKS(PLUGIN_STORE_LOCK_MS)) == pdTRUE;
}

/* Locked. Frees thumbnails that the catalog no longer lists. */
static void drop_unlisted_locked(void)
{
    for(size_t i = 0U; i < SLASHVIBE_HOSTLINK_PLUGIN_MAX; ++i) {
        plugin_thumbnail_t *thumbnail = &s_thumbnails[i];
        if(thumbnail->pixels == NULL || (s_valid && listed(thumbnail->id))) continue;
        heap_caps_free(thumbnail->pixels);
        *thumbnail = (plugin_thumbnail_t){0};
    }
}

bool sv_plugin_store_receive_catalog(const uint8_t *frame, size_t size,
                                     sv_plugin_store_key_t key, uint32_t now_ms,
                                     uint32_t *out_revision)
{
    slashvibe_hostlink_plugin_catalog_t catalog;
    if(!slashvibe_plugin_catalog_parse(frame, size, &catalog)) {
        ESP_LOGW(TAG, "Ignored plugin catalog of %u B", (unsigned)size);
        return false;
    }
    if(!take()) return false;
    if(!s_valid || !same_key(s_key, key)) {
        s_valid = false;
        drop_unlisted_locked();
        s_assembly.active = false;
    }
    s_valid = true;
    s_key = key;
    s_catalog = catalog;
    s_catalog.session_generation = key.generation;
    s_catalog_received_ms = now_ms;
    drop_unlisted_locked();
    (void)xSemaphoreGive(s_lock);
    if(out_revision != NULL) *out_revision = catalog.revision;
    return true;
}

/* Locked. Slot for id, allocating its pixels on first use. */
static plugin_thumbnail_t *slot_locked(uint32_t id)
{
    plugin_thumbnail_t *empty = NULL;
    for(size_t i = 0U; i < SLASHVIBE_HOSTLINK_PLUGIN_MAX; ++i) {
        if(s_thumbnails[i].pixels != NULL && s_thumbnails[i].id == id) return &s_thumbnails[i];
        if(s_thumbnails[i].pixels == NULL && empty == NULL) empty = &s_thumbnails[i];
    }
    return empty;
}

void sv_plugin_store_receive_thumbnail(const uint8_t *frame, size_t size,
                                       sv_plugin_store_key_t key)
{
    uint32_t id = 0U;
    if(!slashvibe_plugin_thumbnail_id(frame, size, &id) || !take()) return;
    const bool admitted = s_valid && same_key(s_key, key) && listed(id);
    (void)xSemaphoreGive(s_lock);
    if(!admitted) {
        s_assembly.active = false;
        return;
    }
    if(s_assembly_pixels == NULL) s_assembly_pixels = allocate_pixels();
    if(s_assembly_pixels == NULL) {
        ESP_LOGW(TAG, "No memory for a plugin thumbnail");
        return;
    }
    /* Only this task touches the assembly buffer until the swap below. */
    if(slashvibe_plugin_thumbnail_accept(&s_assembly, frame, size, s_assembly_pixels) !=
       SLASHVIBE_PLUGIN_THUMBNAIL_COMPLETE) {
        return;
    }
    if(!take()) return;
    plugin_thumbnail_t *slot = s_valid && same_key(s_key, key) && listed(id) ?
        slot_locked(id) : NULL;
    if(slot != NULL) {
        uint8_t *previous = slot->pixels;
        slot->pixels = s_assembly_pixels;
        slot->id = id;
        slot->serial = s_assembly.serial;
        s_assembly_pixels = previous;
    }
    (void)xSemaphoreGive(s_lock);
}

bool sv_plugin_store_read_catalog(slashvibe_hostlink_plugin_catalog_t *out,
                                  sv_plugin_store_key_t key, uint32_t now_ms)
{
    if(out == NULL || !take()) return false;
    const bool current = s_valid && same_key(s_key, key);
    if(current) {
        *out = s_catalog;
        if(out->clock_minutes != SLASHVIBE_HOSTLINK_PLUGIN_CLOCK_UNKNOWN) {
            const uint32_t minutes = (now_ms - s_catalog_received_ms) / PLUGIN_STORE_MINUTE_MS;
            out->clock_minutes = (uint16_t)((out->clock_minutes + minutes) % (24U * 60U));
        }
    }
    (void)xSemaphoreGive(s_lock);
    return current;
}

bool sv_plugin_store_copy_thumbnail(uint32_t id, uint32_t *inout_serial, uint8_t *dst,
                                    size_t stride, sv_plugin_store_key_t key)
{
    const size_t row_bytes = SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_SIDE * 2U;
    if(inout_serial == NULL || dst == NULL || stride < row_bytes || !take()) return false;
    bool copied = false;
    if(s_valid && same_key(s_key, key)) {
        for(size_t i = 0U; i < SLASHVIBE_HOSTLINK_PLUGIN_MAX; ++i) {
            const plugin_thumbnail_t *thumbnail = &s_thumbnails[i];
            if(thumbnail->pixels == NULL || thumbnail->id != id ||
               thumbnail->serial == *inout_serial) {
                continue;
            }
            for(size_t row = 0U; row < SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_SIDE; ++row) {
                memcpy(dst + row * stride, thumbnail->pixels + row * row_bytes, row_bytes);
            }
            *inout_serial = thumbnail->serial;
            copied = true;
            break;
        }
    }
    (void)xSemaphoreGive(s_lock);
    return copied;
}
