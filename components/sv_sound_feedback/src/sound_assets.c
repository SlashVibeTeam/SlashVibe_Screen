#include "slashvibe_sound_assets.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "mbedtls/sha256.h"
#include "nvs.h"

#define SOUND_ASSET_PARTITION_LABEL "storage"
#define SOUND_ASSET_NVS_NAMESPACE "sv_sounds"
#define SOUND_ASSET_BANK_SIZE 0xE0000U
#define SOUND_ASSET_STARTUP_OFFSET 0x00000U
#define SOUND_ASSET_STARTUP_SIZE 0x50000U
#define SOUND_ASSET_ATTENTION_OFFSET 0x50000U
#define SOUND_ASSET_ATTENTION_SIZE 0x30000U
#define SOUND_ASSET_READY_OFFSET 0x80000U
#define SOUND_ASSET_READY_SIZE 0x30000U
#define SOUND_ASSET_ERROR_OFFSET 0xB0000U
#define SOUND_ASSET_ERROR_SIZE 0x30000U
#define SOUND_ASSET_STARTUP_MAX_BYTES 320000U
#define SOUND_ASSET_EVENT_MAX_BYTES 192000U
#define SOUND_ASSET_META_MAGIC 0x53564131U
#define SOUND_ASSET_META_VERSION 1U

_Static_assert(SOUND_ASSET_ERROR_OFFSET + SOUND_ASSET_ERROR_SIZE ==
               SOUND_ASSET_BANK_SIZE,
               "sound asset slots must exactly fill one bank");
_Static_assert(SOUND_ASSET_STARTUP_MAX_BYTES <= SOUND_ASSET_STARTUP_SIZE,
               "startup sound maximum must fit its slot");
_Static_assert(SOUND_ASSET_EVENT_MAX_BYTES <= SOUND_ASSET_ATTENTION_SIZE,
               "event sound maximum must fit every event slot");

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t slot;
    uint8_t bank;
    uint32_t length;
    uint8_t sha256[32];
} sound_asset_metadata_t;

typedef struct {
    bool active;
    sv_sound_asset_slot_t slot;
    uint32_t request_id;
    uint32_t expected_length;
    uint32_t written;
    uint8_t target_bank;
    uint8_t expected_sha256[32];
    mbedtls_sha256_context sha256;
} sound_asset_transfer_t;

static const esp_partition_t *s_partition;
static const uint8_t *s_mapped_assets;
static esp_partition_mmap_handle_t s_mapping;
static sound_asset_transfer_t s_transfer;
static atomic_bool s_transfer_active;
static portMUX_TYPE s_metadata_mux = portMUX_INITIALIZER_UNLOCKED;
static sound_asset_metadata_t s_metadata[SV_SOUND_ASSET_SLOT_COUNT];
static bool s_metadata_valid[SV_SOUND_ASSET_SLOT_COUNT];

static const char *metadata_key(sv_sound_asset_slot_t slot)
{
    static const char *const keys[] = {
        "startup_v1", "attention_v1", "ready_v1", "error_v1",
    };
    return slot < SV_SOUND_ASSET_SLOT_COUNT ? keys[slot] : NULL;
}

static size_t slot_offset(sv_sound_asset_slot_t slot)
{
    static const size_t offsets[] = {
        SOUND_ASSET_STARTUP_OFFSET,
        SOUND_ASSET_ATTENTION_OFFSET,
        SOUND_ASSET_READY_OFFSET,
        SOUND_ASSET_ERROR_OFFSET,
    };
    return slot < SV_SOUND_ASSET_SLOT_COUNT ? offsets[slot] : 0U;
}

static size_t slot_capacity(sv_sound_asset_slot_t slot)
{
    return slot == SV_SOUND_ASSET_STARTUP ? SOUND_ASSET_STARTUP_SIZE :
           slot < SV_SOUND_ASSET_SLOT_COUNT ? SOUND_ASSET_ATTENTION_SIZE : 0U;
}

static size_t bank_slot_offset(sv_sound_asset_slot_t slot, uint8_t bank)
{
    return slot_offset(slot) + (bank == 0U ? 0U : SOUND_ASSET_BANK_SIZE);
}

static size_t slot_max_length(sv_sound_asset_slot_t slot)
{
    return slot == SV_SOUND_ASSET_STARTUP ? SOUND_ASSET_STARTUP_MAX_BYTES :
           slot < SV_SOUND_ASSET_SLOT_COUNT ? SOUND_ASSET_EVENT_MAX_BYTES : 0U;
}

static esp_err_t load_metadata_from_nvs(sv_sound_asset_slot_t slot,
                                        sound_asset_metadata_t *metadata)
{
    const char *key = metadata_key(slot);
    if(key == NULL || metadata == NULL) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle;
    esp_err_t result = nvs_open(SOUND_ASSET_NVS_NAMESPACE, NVS_READONLY, &handle);
    if(result != ESP_OK) return result;
    size_t length = sizeof(*metadata);
    result = nvs_get_blob(handle, key, metadata, &length);
    nvs_close(handle);
    if(result != ESP_OK) return result;
    if(length != sizeof(*metadata) ||
       metadata->magic != SOUND_ASSET_META_MAGIC ||
       metadata->version != SOUND_ASSET_META_VERSION ||
       metadata->slot != (uint8_t)slot || metadata->bank > 1U ||
       metadata->length == 0U || (metadata->length & 1U) != 0U ||
       metadata->length > slot_max_length(slot)) {
        return ESP_ERR_INVALID_VERSION;
    }
    return ESP_OK;
}

static bool metadata_snapshot(sv_sound_asset_slot_t slot,
                              sound_asset_metadata_t *metadata)
{
    if(slot >= SV_SOUND_ASSET_SLOT_COUNT || metadata == NULL) return false;
    taskENTER_CRITICAL(&s_metadata_mux);
    bool valid = s_metadata_valid[slot];
    if(valid) *metadata = s_metadata[slot];
    taskEXIT_CRITICAL(&s_metadata_mux);
    return valid;
}

static void cache_metadata(sv_sound_asset_slot_t slot,
                           const sound_asset_metadata_t *metadata)
{
    if(slot >= SV_SOUND_ASSET_SLOT_COUNT) return;
    taskENTER_CRITICAL(&s_metadata_mux);
    if(metadata != NULL) {
        s_metadata[slot] = *metadata;
        s_metadata_valid[slot] = true;
    } else {
        memset(&s_metadata[slot], 0, sizeof(s_metadata[slot]));
        s_metadata_valid[slot] = false;
    }
    taskEXIT_CRITICAL(&s_metadata_mux);
}

static esp_err_t save_metadata(const sound_asset_metadata_t *metadata)
{
    const char *key = metadata != NULL ?
        metadata_key((sv_sound_asset_slot_t)metadata->slot) : NULL;
    if(key == NULL) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle;
    esp_err_t result = nvs_open(SOUND_ASSET_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if(result != ESP_OK) return result;
    result = nvs_set_blob(handle, key, metadata, sizeof(*metadata));
    if(result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return result;
}

esp_err_t sv_sound_assets_init(void)
{
    s_partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
        SOUND_ASSET_PARTITION_LABEL);
    atomic_store(&s_transfer_active, false);
    if(s_partition == NULL || s_partition->size < 2U * SOUND_ASSET_BANK_SIZE) {
        return ESP_ERR_NOT_FOUND;
    }
    if(s_mapped_assets == NULL) {
        const void *mapped = NULL;
        esp_err_t result = esp_partition_mmap(
            s_partition, 0, 2U * SOUND_ASSET_BANK_SIZE,
            ESP_PARTITION_MMAP_DATA, &mapped, &s_mapping);
        if(result != ESP_OK) return result;
        s_mapped_assets = mapped;
    }
    for(size_t index = 0U; index < SV_SOUND_ASSET_SLOT_COUNT; ++index) {
        sound_asset_metadata_t metadata;
        sv_sound_asset_slot_t slot = (sv_sound_asset_slot_t)index;
        if(load_metadata_from_nvs(slot, &metadata) == ESP_OK) {
            cache_metadata(slot, &metadata);
        } else {
            cache_metadata(slot, NULL);
        }
    }
    return ESP_OK;
}

static void reset_transfer(void)
{
    if(s_transfer.active) mbedtls_sha256_free(&s_transfer.sha256);
    memset(&s_transfer, 0, sizeof(s_transfer));
    atomic_store(&s_transfer_active, false);
}

void sv_sound_asset_abort(void)
{
    reset_transfer();
}

bool sv_sound_asset_transfer_active(void)
{
    return atomic_load(&s_transfer_active);
}

esp_err_t sv_sound_asset_upload_begin(sv_sound_asset_slot_t slot, uint32_t request_id,
                                      uint32_t length, const uint8_t sha256[32])
{
    if(s_partition == NULL || sha256 == NULL || (unsigned)slot >= SV_SOUND_ASSET_SLOT_COUNT)
        return ESP_ERR_INVALID_ARG;
    if(request_id == 0U || length == 0U || (length & 1U) != 0U || length > slot_max_length(slot))
        return ESP_ERR_INVALID_STATE;
    reset_transfer();
    atomic_store(&s_transfer_active, true);
    sound_asset_metadata_t active_metadata;
    uint8_t target_bank = metadata_snapshot(slot, &active_metadata) ?
        (uint8_t)(1U - active_metadata.bank) : 0U;
    esp_err_t result = esp_partition_erase_range(
        s_partition, bank_slot_offset(slot, target_bank), slot_capacity(slot));
    if(result != ESP_OK) {
        reset_transfer();
        return result;
    }

    memset(&s_transfer, 0, sizeof(s_transfer));
    s_transfer.active = true;
    s_transfer.slot = slot;
    s_transfer.request_id = request_id;
    s_transfer.expected_length = length;
    s_transfer.target_bank = target_bank;
    memcpy(s_transfer.expected_sha256, sha256, 32U);
    mbedtls_sha256_init(&s_transfer.sha256);
    if(mbedtls_sha256_starts(&s_transfer.sha256, 0) != 0) {
        reset_transfer();
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t sv_sound_asset_upload_write(sv_sound_asset_slot_t slot, uint32_t request_id,
                                      uint32_t offset, const void *chunk, size_t chunk_length)
{
    if(!s_transfer.active || chunk == NULL || chunk_length == 0 || slot != s_transfer.slot ||
       request_id != s_transfer.request_id || offset != s_transfer.written) {
        reset_transfer();
        return ESP_ERR_INVALID_ARG;
    }
    if(chunk_length > s_transfer.expected_length - s_transfer.written) {
        reset_transfer();
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t result = esp_partition_write(
        s_partition,
        bank_slot_offset(s_transfer.slot, s_transfer.target_bank) + s_transfer.written,
        chunk, chunk_length);
    if(result != ESP_OK) {
        reset_transfer();
        return result;
    }
    if(mbedtls_sha256_update(&s_transfer.sha256, chunk, chunk_length) != 0) {
        reset_transfer();
        return ESP_FAIL;
    }
    s_transfer.written += (uint32_t)chunk_length;
    return ESP_OK;
}

esp_err_t sv_sound_asset_upload_end(sv_sound_asset_slot_t slot, uint32_t request_id)
{
    if(!s_transfer.active || slot != s_transfer.slot || request_id != s_transfer.request_id ||
       s_transfer.written != s_transfer.expected_length) {
        reset_transfer();
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t actual_sha256[32];
    if(mbedtls_sha256_finish(&s_transfer.sha256, actual_sha256) != 0 ||
       memcmp(actual_sha256, s_transfer.expected_sha256, 32U) != 0) {
        reset_transfer();
        return ESP_ERR_INVALID_CRC;
    }
    sound_asset_metadata_t metadata = {
        .magic = SOUND_ASSET_META_MAGIC,
        .version = SOUND_ASSET_META_VERSION,
        .slot = (uint8_t)slot,
        .bank = s_transfer.target_bank,
        .length = s_transfer.expected_length,
    };
    memcpy(metadata.sha256, actual_sha256, sizeof(metadata.sha256));
    esp_err_t result = save_metadata(&metadata);
    if(result == ESP_OK) cache_metadata(slot, &metadata);
    reset_transfer();
    return result;
}

esp_err_t sv_sound_asset_clear_slot(sv_sound_asset_slot_t slot)
{
    if((unsigned)slot >= SV_SOUND_ASSET_SLOT_COUNT) return ESP_ERR_INVALID_STATE;
    reset_transfer();
    nvs_handle_t handle;
    esp_err_t result = nvs_open(SOUND_ASSET_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if(result != ESP_OK) return result;
    result = nvs_erase_key(handle, metadata_key(slot));
    if(result == ESP_ERR_NVS_NOT_FOUND) result = ESP_OK;
    if(result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    if(result == ESP_OK) cache_metadata(slot, NULL);
    return result;
}

bool sv_sound_asset_info(sv_sound_asset_slot_t slot, size_t *length)
{
    sound_asset_metadata_t metadata;
    if(s_partition == NULL || !metadata_snapshot(slot, &metadata)) {
        return false;
    }
    if(length != NULL) *length = metadata.length;
    return true;
}

esp_err_t sv_sound_asset_read(sv_sound_asset_slot_t slot,
                              size_t offset,
                              void *buffer,
                              size_t length)
{
    sound_asset_metadata_t metadata;
    if(buffer == NULL || length == 0U ||
       s_partition == NULL || s_mapped_assets == NULL || !metadata_snapshot(slot, &metadata) ||
       offset > metadata.length || length > metadata.length - offset) {
        return ESP_ERR_INVALID_ARG;
    }
    /* Playback may use a PSRAM stack: read through cache without disabling it. */
    memcpy(buffer, s_mapped_assets + bank_slot_offset(slot, metadata.bank) + offset, length);
    return ESP_OK;
}
