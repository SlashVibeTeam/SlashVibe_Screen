#include "slashvibe_ui_asset_boot.h"

#include <string.h>
#include "esp_app_desc.h"
#include "esp_flash.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "mbedtls/sha256.h"
#include "sdkconfig.h"
#include "slashvibe_ui_asset_metadata.h"

static sv_ui_asset_boot_status_t s_status;
static sv_ui_asset_capability_t s_capability;
static sv_ui_asset_ready_cb_t s_resources_ready;
static void *s_resources_context;

void sv_ui_asset_hex_sha256(const uint8_t digest[32], char text[65])
{
    static const char hex[] = "0123456789abcdef";
    for(unsigned i = 0U; i < 32U; ++i) {
        text[i * 2U] = hex[digest[i] >> 4]; text[i * 2U + 1U] = hex[digest[i] & 15U];
    }
    text[64] = '\0';
}

typedef struct { const esp_partition_t *partition; esp_err_t error; } boot_reader_t;
static bool read_pack(void *context, size_t offset, void *buffer, size_t size)
{
    boot_reader_t *reader = context;
    reader->error = esp_partition_read(reader->partition, offset, buffer, size);
    return reader->error == ESP_OK;
}

static esp_err_t hash_partition(const esp_partition_t *partition, size_t size, uint8_t digest[32])
{
    uint8_t buffer[256];
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    esp_err_t result = mbedtls_sha256_starts(&sha, 0) == 0 ? ESP_OK : ESP_FAIL;
    for(size_t offset = 0U; result == ESP_OK && offset < size;) {
        size_t count = size - offset < sizeof(buffer) ? size - offset : sizeof(buffer);
        result = esp_partition_read(partition, offset, buffer, count);
        if(result == ESP_OK && mbedtls_sha256_update(&sha, buffer, count) != 0) result = ESP_FAIL;
        offset += count;
    }
    if(result == ESP_OK && mbedtls_sha256_finish(&sha, digest) != 0) result = ESP_FAIL;
    mbedtls_sha256_free(&sha);
    return result;
}

static esp_err_t inspect_layout(void)
{
    static const char expected[] = "c689c2bb91d1bd2692503275fdc3a7eb9c0dba9a3af864ac8dd4354367905bba";
    mbedtls_sha256_context sha;
    uint8_t buffer[256];
    mbedtls_sha256_init(&sha);
    esp_err_t result = mbedtls_sha256_starts(&sha, 0) == 0 ? ESP_OK : ESP_FAIL;
    for(unsigned offset = 0U; result == ESP_OK && offset < 3072U; offset += sizeof(buffer)) {
        result = esp_flash_read(NULL, buffer, 0x8000U + offset, sizeof(buffer));
        if(result == ESP_OK && mbedtls_sha256_update(&sha, buffer, sizeof(buffer)) != 0) result = ESP_FAIL;
    }
    if(result == ESP_OK && mbedtls_sha256_finish(&sha, s_capability.layout_sha256) != 0) result = ESP_FAIL;
    mbedtls_sha256_free(&sha);
    if(result != ESP_OK) return result;
    char actual[65];
    sv_ui_asset_hex_sha256(s_capability.layout_sha256, actual);
    return strcmp(actual, expected) == 0 && sv_ui_asset_metadata_layout_valid() ? ESP_OK : ESP_ERR_INVALID_STATE;
}

void sv_ui_asset_boot_init(sv_ui_asset_ready_cb_t resources_ready, void *readiness_context)
{
    if(s_status.initialized) return;
    s_resources_ready = resources_ready;
    s_resources_context = readiness_context;
    s_status.initialized = true;
    s_status.error = ESP_ERR_INVALID_STATE;
    strcpy(s_status.partition, "-");
    strncpy(s_capability.profile, CONFIG_SLASHVIBE_BOARD_PROFILE_NAME, sizeof(s_capability.profile) - 1U);
    esp_err_t layout_result = inspect_layout();
#if SLASHVIBE_UI_ASSET_OTA
    s_capability.supported = layout_result == ESP_OK &&
        strcmp(s_capability.profile, "real_v6_boe_3_97_no_small") == 0;
#else
    (void)layout_result;
#endif
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *app = esp_app_get_description();
    if(running == NULL || app == NULL) return;
    unsigned slot;
    if(running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) slot = 0U;
    else if(running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) slot = 1U;
    else return;
    const char *label = slot == 0U ? "ui_assets_0" : "ui_assets_1";
    strcpy(s_status.partition, label);
    sv_ui_asset_metadata_record_t record;
    sv_ui_asset_metadata_state_t metadata_state;
    esp_err_t metadata_result = sv_ui_asset_metadata_load(slot, &record, &metadata_state);
    /* Bad records cannot be treated as older versions of none to bypass the pending verify process. */
    if(metadata_result != ESP_OK || metadata_state == SV_UI_ASSET_METADATA_CORRUPT) {
        s_status.bundle_required = true;
        s_status.error = metadata_result != ESP_OK ? metadata_result : ESP_ERR_INVALID_CRC;
        return;
    }
    s_status.bundle_required = metadata_state == SV_UI_ASSET_METADATA_VALID &&
        memcmp(record.app_elf_sha256, app->app_elf_sha256, 32) == 0;
    if(s_status.bundle_required) memcpy(s_status.bundle_id, record.bundle_id, 32);
    if(s_status.bundle_required && layout_result != ESP_OK) { s_status.error = layout_result; return; }
    const esp_partition_t *assets = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_SPIFFS, label);
    if(assets == NULL || assets->size != 0x380000U || assets->address != (slot == 0U ? 0x390000U : 0xa10000U)) return;
    uint8_t header[32];
    s_status.error = esp_partition_read(assets, 0U, header, sizeof(header));
    if(s_status.error != ESP_OK) return;
    uint32_t payload = (uint32_t)header[20] | (uint32_t)header[21] << 8 |
        (uint32_t)header[22] << 16 | (uint32_t)header[23] << 24;
    if(payload > assets->size - sizeof(header)) { s_status.error = ESP_ERR_INVALID_SIZE; return; }
    s_status.size = payload + sizeof(header);
    boot_reader_t context = {.partition = assets, .error = ESP_OK};
    sv_ui_asset_pack_reader_t reader = {.read = read_pack, .context = &context, .image_size = s_status.size};
    sv_ui_asset_pack_info_t pack;
    sv_ui_asset_pack_result_t pack_result = sv_ui_asset_pack_validate(&reader, true, &pack);
    if(pack_result != SV_UI_ASSET_PACK_OK) {
        s_status.error = context.error != ESP_OK ? context.error : ESP_ERR_INVALID_RESPONSE;
        return;
    }
    s_status.schema = pack.schema;
    memcpy(s_status.pack_version, pack.pack_version, sizeof(s_status.pack_version));
    s_status.error = hash_partition(assets, s_status.size, s_status.sha256);
    if(s_status.error != ESP_OK) return;
    if(s_status.bundle_required && (record.phase != SV_UI_ASSET_PHASE_APP_PREPARED ||
       !sv_ui_asset_metadata_matches_assets(&record, s_status.size, s_status.sha256, &pack))) {
        s_status.error = ESP_ERR_INVALID_CRC;
        return;
    }
    s_status.verified = true;
}

void sv_ui_asset_boot_get_status(sv_ui_asset_boot_status_t *status)
{
    if(status == NULL) return;
    *status = s_status;
    status->ready = s_resources_ready != NULL &&
        s_resources_ready(status->partition, s_resources_context);
}
void sv_ui_asset_boot_get_capability(sv_ui_asset_capability_t *capability)
{
    if(capability != NULL) *capability = s_capability;
}
bool sv_ui_asset_boot_confirmation_allowed(void)
{
    if(!s_status.initialized) return false;
    if(!s_status.bundle_required) return true;
    sv_ui_asset_boot_status_t status;
    sv_ui_asset_boot_get_status(&status);
    return status.verified && status.ready;
}
