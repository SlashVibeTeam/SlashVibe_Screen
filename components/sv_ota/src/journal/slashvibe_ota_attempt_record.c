#include "slashvibe_ota_attempt_record.h"

#include <limits.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "nvs.h"

#define SV_OTA_ATTEMPT_RECORD_VERSION 1U
#define SV_OTA_ATTEMPT_NVS_NAMESPACE "sv_boot"
#define SV_OTA_ATTEMPT_NVS_RECORD "ota_attempt"
#define SV_OTA_ATTEMPT_NVS_ACK "ota_ack"

typedef struct {
    uint32_t version;
    uint32_t sequence;
    char partition_label[SV_OTA_ATTEMPT_PARTITION_LABEL_MAX];
    uint8_t reserved[3];
    uint8_t app_elf_sha256[SV_OTA_ATTEMPT_SHA256_SIZE];
} sv_ota_attempt_persisted_t;

_Static_assert(sizeof(sv_ota_attempt_persisted_t) == 60,
               "Unexpected OTA attempt record layout");

static bool persisted_record_valid(const sv_ota_attempt_persisted_t *record)
{
    return record != NULL &&
           record->version == SV_OTA_ATTEMPT_RECORD_VERSION &&
           record->sequence != 0 &&
           memchr(record->partition_label,
                  '\0',
                  sizeof(record->partition_label)) != NULL;
}

static esp_err_t read_persisted_record(nvs_handle_t handle,
                                       sv_ota_attempt_persisted_t *record)
{
    size_t length = sizeof(*record);
    memset(record, 0, sizeof(*record));
    const esp_err_t result = nvs_get_blob(handle,
                                          SV_OTA_ATTEMPT_NVS_RECORD,
                                          record,
                                          &length);
    if(result != ESP_OK) {
        return result;
    }
    if(length != sizeof(*record) || !persisted_record_valid(record)) {
        return ESP_ERR_INVALID_VERSION;
    }
    return ESP_OK;
}

esp_err_t sv_ota_attempt_record_arm(const esp_partition_t *partition,
                                    uint32_t *sequence)
{
    if(partition == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_app_desc_t description;
    esp_err_t result = esp_ota_get_partition_description(partition, &description);
    if(result != ESP_OK) {
        return result;
    }

    nvs_handle_t handle;
    result = nvs_open(SV_OTA_ATTEMPT_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if(result != ESP_OK) {
        return result;
    }

    sv_ota_attempt_persisted_t previous;
    uint32_t next_sequence = 1;
    if(read_persisted_record(handle, &previous) == ESP_OK) {
        next_sequence = previous.sequence == UINT32_MAX
                            ? 1
                            : previous.sequence + 1;
    }

    sv_ota_attempt_persisted_t record = {
        .version = SV_OTA_ATTEMPT_RECORD_VERSION,
        .sequence = next_sequence,
    };
    strlcpy(record.partition_label,
            partition->label,
            sizeof(record.partition_label));
    memcpy(record.app_elf_sha256,
           description.app_elf_sha256,
           sizeof(record.app_elf_sha256));

    result = nvs_set_blob(handle,
                          SV_OTA_ATTEMPT_NVS_RECORD,
                          &record,
                          sizeof(record));
    if(result == ESP_OK) {
        result = nvs_erase_key(handle, SV_OTA_ATTEMPT_NVS_ACK);
        if(result == ESP_ERR_NVS_NOT_FOUND) {
            result = ESP_OK;
        }
    }
    if(result == ESP_OK) {
        result = nvs_commit(handle);
    }
    nvs_close(handle);

    if(result == ESP_OK && sequence != NULL) {
        *sequence = next_sequence;
    }
    return result;
}

esp_err_t sv_ota_attempt_record_load(sv_ota_attempt_record_t *record,
                                     bool *acknowledged)
{
    if(record == NULL || acknowledged == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t result = nvs_open(SV_OTA_ATTEMPT_NVS_NAMESPACE,
                                NVS_READONLY,
                                &handle);
    if(result != ESP_OK) {
        return result;
    }

    sv_ota_attempt_persisted_t persisted;
    result = read_persisted_record(handle, &persisted);
    uint32_t acknowledged_sequence = 0;
    if(result == ESP_OK) {
        const esp_err_t ack_result = nvs_get_u32(handle,
                                                 SV_OTA_ATTEMPT_NVS_ACK,
                                                 &acknowledged_sequence);
        if(ack_result != ESP_OK && ack_result != ESP_ERR_NVS_NOT_FOUND) {
            result = ack_result;
        }
    }
    nvs_close(handle);
    if(result != ESP_OK) {
        return result;
    }

    *record = (sv_ota_attempt_record_t) {
        .sequence = persisted.sequence,
    };
    strlcpy(record->partition_label,
            persisted.partition_label,
            sizeof(record->partition_label));
    memcpy(record->app_elf_sha256,
           persisted.app_elf_sha256,
           sizeof(record->app_elf_sha256));
    *acknowledged = acknowledged_sequence == persisted.sequence;
    return ESP_OK;
}

bool sv_ota_attempt_record_matches_identity(
    const sv_ota_attempt_record_t *record,
    const char *partition_label,
    const uint8_t *app_elf_sha256,
    size_t sha_length)
{
    return record != NULL &&
           partition_label != NULL &&
           app_elf_sha256 != NULL &&
           sha_length == sizeof(record->app_elf_sha256) &&
           strcmp(record->partition_label, partition_label) == 0 &&
           memcmp(record->app_elf_sha256,
                  app_elf_sha256,
                  sizeof(record->app_elf_sha256)) == 0;
}

esp_err_t sv_ota_attempt_record_acknowledge(uint32_t sequence)
{
    if(sequence == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t result = nvs_open(SV_OTA_ATTEMPT_NVS_NAMESPACE,
                                NVS_READWRITE,
                                &handle);
    if(result != ESP_OK) {
        return result;
    }

    sv_ota_attempt_persisted_t record;
    result = read_persisted_record(handle, &record);
    if(result == ESP_OK && record.sequence != sequence) {
        result = ESP_ERR_INVALID_STATE;
    }
    if(result == ESP_OK) {
        result = nvs_set_u32(handle, SV_OTA_ATTEMPT_NVS_ACK, sequence);
    }
    if(result == ESP_OK) {
        result = nvs_commit(handle);
    }
    nvs_close(handle);
    return result;
}
