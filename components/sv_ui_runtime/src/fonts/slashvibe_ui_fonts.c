#include "slashvibe_ui_fonts.h"

#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"
#if !CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED
#include "esp_mmap_assets.h"
#include "esp_ota_ops.h"
#endif

enum {
    /* Headroom for all theme variants and Markdown's Latin/symbol chains. */
    SV_UI_FONT_CACHE_CAPACITY = 64,
};

typedef struct {
    const lv_font_t *primary;
    const lv_font_t *fallback;
    lv_font_t font;
} sv_ui_font_cache_entry_t;

static sv_ui_font_cache_entry_t s_font_cache[SV_UI_FONT_CACHE_CAPACITY];
static size_t s_font_cache_count;
static lv_font_t *s_cjk_16;
static lv_font_t *s_cjk_24;
static lv_font_t *s_cjk_26;
static lv_font_t *s_cjk_32;
#if !CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED
static mmap_assets_handle_t s_ui_assets;
#endif
static const char *s_ui_assets_partition = "unavailable";
static bool s_common_fonts_initialized;
static bool s_common_fonts_ready;

static const char *TAG = "ui_fonts";

static void publish_resource_health(sv_ui_resource_health_reason_t reason)
{
    sv_ui_resource_health_set(reason, s_ui_assets_partition);
    ESP_LOGI(TAG, "SVHEALTH:UI_ASSETS state=%s reason=%s partition=%s",
             reason == SV_UI_RESOURCE_HEALTH_READY ? "ready" : "degraded",
             sv_ui_resource_health_reason_name(reason), s_ui_assets_partition);
}

#if CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED
extern const uint8_t s_cjk16_start[] asm("_binary_slashvibe_ui_cjk16_bin_start");
extern const uint8_t s_cjk16_end[] asm("_binary_slashvibe_ui_cjk16_bin_end");
extern const uint8_t s_cjk24_start[] asm("_binary_slashvibe_ui_cjk24_bin_start");
extern const uint8_t s_cjk24_end[] asm("_binary_slashvibe_ui_cjk24_bin_end");
extern const uint8_t s_cjk26_start[] asm("_binary_slashvibe_ui_cjk26_bin_start");
extern const uint8_t s_cjk26_end[] asm("_binary_slashvibe_ui_cjk26_bin_end");
extern const uint8_t s_cjk32_start[] asm("_binary_slashvibe_ui_cjk32_bin_start");
extern const uint8_t s_cjk32_end[] asm("_binary_slashvibe_ui_cjk32_bin_end");
extern const uint8_t s_manifest_start[] asm("_binary_slashvibe_ui_manifest_txt_start");
extern const uint8_t s_manifest_end[] asm("_binary_slashvibe_ui_manifest_txt_end");

static const uint8_t *find_asset(const char *name, uint32_t *size)
{
    static const struct {
        const char *name;
        const uint8_t *start;
        const uint8_t *end;
    } assets[] = {
        {"cjk16.bin", s_cjk16_start, s_cjk16_end},
        {"cjk24.bin", s_cjk24_start, s_cjk24_end},
        {"cjk26.bin", s_cjk26_start, s_cjk26_end},
        {"cjk32.bin", s_cjk32_start, s_cjk32_end},
        {"manifest.txt", s_manifest_start, s_manifest_end},
    };
    for(size_t index = 0; index < sizeof(assets) / sizeof(assets[0]); ++index) {
        if(strcmp(assets[index].name, name) != 0) continue;
        *size = (uint32_t)((uintptr_t)assets[index].end - (uintptr_t)assets[index].start);
        return assets[index].start;
    }
    return NULL;
}

static void release_asset_backend(void)
{
}
#else
static const char *partition_for_running_app(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if(running != NULL && running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) {
        return "ui_assets_1";
    }
    return "ui_assets_0";
}

static const uint8_t *find_asset(const char *name, uint32_t *size)
{
    const int count = mmap_assets_get_stored_files(s_ui_assets);
    for(int index = 0; index < count; ++index) {
        const char *candidate = mmap_assets_get_name(s_ui_assets, index);
        if(candidate == NULL || strcmp(candidate, name) != 0) continue;
        int stored_size = mmap_assets_get_size(s_ui_assets, index);
        if(stored_size <= 2) return NULL;
        *size = (uint32_t)stored_size - 2U;
        return mmap_assets_get_mem(s_ui_assets, index);
    }
    return NULL;
}

static void release_asset_backend(void)
{
    if(s_ui_assets != NULL) mmap_assets_del(s_ui_assets);
    s_ui_assets = NULL;
}
#endif

static bool manifest_is_compatible(void)
{
    static const char required[] = "SVUI1\nschema=1\n";
    uint32_t size = 0;
    const uint8_t *manifest = find_asset("manifest.txt", &size);
    return manifest != NULL && size >= sizeof(required) - 1U &&
           memcmp(manifest, required, sizeof(required) - 1U) == 0;
}

static lv_font_t *load_font_asset(const char *name)
{
    uint32_t size = 0;
    const uint8_t *data = find_asset(name, &size);
    return data != NULL ? lv_binfont_create_from_buffer((void *)data, size) : NULL;
}

static void release_loaded_fonts(void)
{
    lv_font_t *fonts[] = {s_cjk_16, s_cjk_24, s_cjk_26, s_cjk_32};
    for(size_t index = 0; index < sizeof(fonts) / sizeof(fonts[0]); ++index) {
        if(fonts[index] != NULL) lv_binfont_destroy(fonts[index]);
    }
    s_cjk_16 = NULL;
    s_cjk_24 = NULL;
    s_cjk_26 = NULL;
    s_cjk_32 = NULL;
}

static void init_common_fonts(void)
{
    if(s_common_fonts_initialized) return;
    s_common_fonts_initialized = true;
#if CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED
    s_ui_assets_partition = "app_embedded";
#else
    s_ui_assets_partition = partition_for_running_app();

    const mmap_assets_config_t config = {
        .partition_label = s_ui_assets_partition,
        .flags = {
            .mmap_enable = true,
            .full_check = true,
            .metadata_check = true,
        },
    };
    esp_err_t result = mmap_assets_new(&config, &s_ui_assets);
    if(result != ESP_OK) {
        ESP_LOGE(TAG, "UI asset pack %s unavailable or incompatible: %s",
                 s_ui_assets_partition, esp_err_to_name(result));
        publish_resource_health(SV_UI_RESOURCE_HEALTH_PARTITION_UNAVAILABLE);
        return;
    }
#endif
    if(!manifest_is_compatible()) {
        ESP_LOGE(TAG, "UI asset pack %s manifest is incompatible",
                 s_ui_assets_partition);
        publish_resource_health(SV_UI_RESOURCE_HEALTH_MANIFEST_INCOMPATIBLE);
        release_asset_backend();
        return;
    }

    s_cjk_16 = load_font_asset("cjk16.bin");
    s_cjk_24 = load_font_asset("cjk24.bin");
    s_cjk_26 = load_font_asset("cjk26.bin");
    s_cjk_32 = load_font_asset("cjk32.bin");
    if(s_cjk_16 == NULL || s_cjk_24 == NULL ||
       s_cjk_26 == NULL || s_cjk_32 == NULL) {
        ESP_LOGE(TAG, "UI asset pack %s is missing a required font",
                 s_ui_assets_partition);
        publish_resource_health(SV_UI_RESOURCE_HEALTH_REQUIRED_FONT_MISSING);
        release_loaded_fonts();
        release_asset_backend();
        return;
    }
    s_common_fonts_ready = true;
    publish_resource_health(SV_UI_RESOURCE_HEALTH_READY);
    ESP_LOGI(TAG, "Loaded CJK UI fonts from %s", s_ui_assets_partition);
}

static const lv_font_t *fallback_for_primary(const lv_font_t *primary)
{
    init_common_fonts();
    if(!s_common_fonts_ready) return NULL;
    if(primary->line_height >= 31) return s_cjk_32;
    if(primary->line_height >= 23) return s_cjk_24;
    return s_cjk_16;
}

const lv_font_t *sv_ui_cjk_font(void)
{
    init_common_fonts();
    return s_common_fonts_ready ? s_cjk_16 : &lv_font_montserrat_16;
}

const lv_font_t *sv_ui_font_with_cjk_fallback(const lv_font_t *primary)
{
    if(primary == NULL) return NULL;
    const lv_font_t *fallback = fallback_for_primary(primary);
    if(fallback == NULL) return primary;

    for(size_t i = 0; i < s_font_cache_count; ++i) {
        if(s_font_cache[i].primary == primary &&
           s_font_cache[i].fallback == fallback) return &s_font_cache[i].font;
    }
    if(s_font_cache_count >= SV_UI_FONT_CACHE_CAPACITY) {
        LV_LOG_WARN("CJK fallback font cache exhausted");
        return primary;
    }

    sv_ui_font_cache_entry_t *entry = &s_font_cache[s_font_cache_count++];
    entry->primary = primary;
    entry->fallback = fallback;
    entry->font = *primary;
    entry->font.fallback = fallback;
    return &entry->font;
}

const lv_font_t *sv_ui_font_with_mission_cjk_fallback(
    const lv_font_t *primary)
{
    if(primary == NULL) return NULL;
    init_common_fonts();
    if(!s_common_fonts_ready) return primary;
    const lv_font_t *fallback = s_cjk_26;
    for(size_t i = 0; i < s_font_cache_count; ++i) {
        if(s_font_cache[i].primary == primary &&
           s_font_cache[i].fallback == fallback) return &s_font_cache[i].font;
    }
    if(s_font_cache_count >= SV_UI_FONT_CACHE_CAPACITY) return primary;
    sv_ui_font_cache_entry_t *entry = &s_font_cache[s_font_cache_count++];
    entry->primary = primary;
    entry->fallback = fallback;
    entry->font = *primary;
    entry->font.fallback = fallback;
    return &entry->font;
}

const lv_font_t *sv_ui_font_with_mission_cjk_bold_fallback(
    const lv_font_t *primary)
{
    if(primary == NULL) return NULL;
    init_common_fonts();
    if(!s_common_fonts_ready) return primary;
    const lv_font_t *fallback = s_cjk_26;
    for(size_t i = 0; i < s_font_cache_count; ++i) {
        if(s_font_cache[i].primary == primary &&
           s_font_cache[i].fallback == fallback) return &s_font_cache[i].font;
    }
    if(s_font_cache_count >= SV_UI_FONT_CACHE_CAPACITY) return primary;
    sv_ui_font_cache_entry_t *entry = &s_font_cache[s_font_cache_count++];
    entry->primary = primary;
    entry->fallback = fallback;
    entry->font = *primary;
    entry->font.fallback = fallback;
    return &entry->font;
}

bool sv_ui_font_assets_ready(void)
{
    init_common_fonts();
    return s_common_fonts_ready;
}

const char *sv_ui_font_assets_partition(void)
{
    init_common_fonts();
    return s_ui_assets_partition;
}

sv_ui_resource_health_t sv_ui_font_assets_health(void)
{
    init_common_fonts();
    return sv_ui_resource_health_snapshot();
}
