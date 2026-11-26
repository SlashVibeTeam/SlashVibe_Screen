#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nvs.h"
#include "slashvibe_settings_service.h"

static uint8_t flash[16], staged[10];
static size_t length;
static unsigned writes, notifications;
static bool namespace_exists, fail_read, fail_commit, fail_apply;
static sv_settings_t hardware;

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out)
{
    assert(strcmp(ns, "sv_settings") == 0);
    if(mode == NVS_READONLY && !namespace_exists) return ESP_ERR_NVS_NOT_FOUND;
    *out = 1;
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *size)
{
    assert(h == 1 && strcmp(key, "config") == 0);
    if(fail_read) return ESP_FAIL;
    if(length == 0) return ESP_ERR_NVS_NOT_FOUND;
    if(length > *size) return ESP_ERR_INVALID_SIZE;
    memcpy(out, flash, length);
    *size = length;
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t size)
{
    assert(h == 1 && strcmp(key, "config") == 0 && size == sizeof(staged));
    memcpy(staged, data, size);
    ++writes;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    assert(h == 1);
    if(fail_commit) return ESP_FAIL;
    memcpy(flash, staged, sizeof(staged));
    length = sizeof(staged);
    namespace_exists = true;
    return ESP_OK;
}

void nvs_close(nvs_handle_t h) { assert(h == 1); }
bool sv_settings_prepare_persistence(void) { return true; }
void sv_settings_schedule_persistence(void) { ++notifications; }
static esp_err_t apply(const sv_settings_t *s, uint32_t mask)
{
    assert(mask);
    hardware = *s;
    if(!fail_apply) return ESP_OK;
    fail_apply = false;
    return ESP_FAIL;
}
static void readback(sv_settings_t *s) { *s = hardware; }
static const sv_settings_platform_t platform = {.apply = apply, .readback = readback};

static void invalid_config_preserved(void)
{
    unsigned before = writes;
    sv_settings_t untouched = {.revision = 99, .brightness_percent = 37};
    assert(sv_settings_load(&untouched) != ESP_OK);
    assert(untouched.revision == 99 && untouched.brightness_percent == 37);
    assert(sv_settings_init(&platform) == ESP_OK);
    sv_settings_view_t view;
    assert(sv_settings_read_view(&view, 0) == ESP_OK);
    assert(view.persistence == SV_SETTINGS_STORAGE_UNKNOWN && view.load_errors > 0);
    assert(hardware.brightness_percent == 100 && writes == before);
}

int main(void)
{
    const uint8_t defaults[] = {1,1,0,0,0,0,100,1,1,0};
    assert(sv_settings_init(&platform) == ESP_OK && writes == 1);
    assert(length == 10 && memcmp(flash, defaults, 10) == 0);
    length = 0; /* Namespace contains only unrelated or obsolete keys. */
    fail_commit = true;
    assert(sv_settings_init(&platform) == ESP_OK && notifications == 1);
    sv_settings_view_t view;
    assert(sv_settings_read_view(&view, 0) == ESP_OK && view.persistence == SV_SETTINGS_STORAGE_FAILED);
    fail_commit = false;
    assert(sv_settings_service_retry_persistence() == ESP_OK);
    sv_settings_t saved = sv_settings_defaults();
    saved.revision = 0x12345678;
    saved.startup_sound_enabled = false;
    saved.startup_preset = 2;
    assert(sv_settings_save(&saved) == ESP_OK);
    const uint8_t expected[] = {1,0x78,0x56,0x34,0x12,0,100,1,0,2};
    assert(memcmp(flash,expected,10) == 0);
    assert(sv_settings_init(&platform) == ESP_OK && !hardware.startup_sound_enabled);
    sv_settings_t patch = {.brightness_percent = 60};
    assert(sv_settings_apply_deferred(1, SV_SETTINGS_FIELD_BRIGHTNESS, &patch, &view) == SV_SETTINGS_SYNC_REVISION_CONFLICT);
    fail_apply = true;
    assert(sv_settings_apply_deferred(saved.revision, SV_SETTINGS_FIELD_BRIGHTNESS, &patch, &view) == SV_SETTINGS_SYNC_APPLY_FAILED);
    assert(hardware.brightness_percent == 100 && view.snapshot.revision == saved.revision);
    assert(sv_settings_apply_deferred(saved.revision, SV_SETTINGS_FIELD_BRIGHTNESS, &patch, &view) == SV_SETTINGS_SYNC_OK);
    assert(view.persistence == SV_SETTINGS_STORAGE_PENDING && view.snapshot.revision == saved.revision+1);
    fail_commit = true;
    assert(sv_settings_service_retry_persistence() == ESP_FAIL);
    assert(sv_settings_read_view(&view, 0) == ESP_OK && view.persistence == SV_SETTINGS_STORAGE_FAILED);
    fail_commit = false;
    assert(sv_settings_service_retry_persistence() == ESP_OK);
    assert(sv_settings_read_view(&view, 0) == ESP_OK && view.persistence == SV_SETTINGS_STORAGE_STORED);
    assert(sv_settings_load(&saved) == ESP_OK && saved.brightness_percent == 60);
    assert(sv_settings_init(&platform) == ESP_OK && hardware.revision == 0x12345679 &&
           !hardware.startup_sound_enabled && hardware.sound_effects && hardware.startup_preset == 2);
    for(unsigned i=0; i<10; ++i) {
        memcpy(flash,defaults,10);
        if(i >= 1 && i <= 4) memset(flash+1,0,4);
        else flash[i] = 255;
        invalid_config_preserved();
    }
    length = 9; invalid_config_preserved();
    length = 11; invalid_config_preserved();
    length = 10; memcpy(flash,defaults,10); fail_read=true; invalid_config_preserved();
    puts("settings storage, boot, rollback and persistence checks passed");
}
