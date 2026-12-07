#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_partition.h"

#define SV_OTA_HEALTH_NVS_NAMESPACE "sv_boot_v2"

#ifdef __cplusplus
extern "C" {
#endif

#define SV_OTA_ATTEMPT_PARTITION_LABEL_MAX 17U
#define SV_OTA_ATTEMPT_SHA256_SIZE 32U

typedef struct {
    uint32_t sequence;
    char partition_label[SV_OTA_ATTEMPT_PARTITION_LABEL_MAX];
    uint8_t app_elf_sha256[SV_OTA_ATTEMPT_SHA256_SIZE];
} sv_ota_attempt_record_t;

esp_err_t sv_ota_attempt_record_arm(const esp_partition_t *partition,
                                    uint32_t *sequence);
esp_err_t sv_ota_attempt_record_load(sv_ota_attempt_record_t *record,
                                     bool *acknowledged);
bool sv_ota_attempt_record_matches_identity(
    const sv_ota_attempt_record_t *record,
    const char *partition_label,
    const uint8_t *app_elf_sha256,
    size_t sha_length);
esp_err_t sv_ota_attempt_record_acknowledge(uint32_t sequence);

#ifdef __cplusplus
}
#endif
