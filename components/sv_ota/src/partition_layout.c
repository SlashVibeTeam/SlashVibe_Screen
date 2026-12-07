#include "sv_partition_layout.h"

#include <string.h>

#include "esp_flash.h"
#include "mbedtls/sha256.h"
#include "sdkconfig.h"
#include "sv_partition_layout_generated.h"

static bool s_valid;
static uint8_t s_digest[32];

esp_err_t sv_partition_layout_init(void)
{
    static const uint8_t expected[32] = SV_V6_PARTITION_TABLE_SHA256;
    uint8_t buffer[256];
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    esp_err_t result = mbedtls_sha256_starts(&sha, 0) == 0 ? ESP_OK : ESP_FAIL;
    for(unsigned offset = 0U; result == ESP_OK && offset < SV_V6_PARTITION_TABLE_LENGTH;
        offset += sizeof(buffer)) {
        result = esp_flash_read(NULL, buffer, CONFIG_PARTITION_TABLE_OFFSET + offset, sizeof(buffer));
        if(result == ESP_OK && mbedtls_sha256_update(&sha, buffer, sizeof(buffer)) != 0) {
            result = ESP_FAIL;
        }
    }
    if(result == ESP_OK && mbedtls_sha256_finish(&sha, s_digest) != 0) {
        result = ESP_FAIL;
    }
    mbedtls_sha256_free(&sha);
    s_valid = result == ESP_OK && memcmp(s_digest, expected, sizeof(expected)) == 0;
    return result == ESP_OK && !s_valid ? ESP_ERR_INVALID_STATE : result;
}

bool sv_partition_layout_read_sha256(uint8_t digest[32])
{
    if(!s_valid) return false;
    memcpy(digest, s_digest, sizeof(s_digest));
    return true;
}

uint32_t sv_partition_layout_app_capacity(void)
{
    return SV_V6_APP_SLOT_SIZE;
}
