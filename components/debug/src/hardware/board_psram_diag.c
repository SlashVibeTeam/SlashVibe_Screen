#include "board_psram_diag.h"

#include <stdio.h>
#include <stdint.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sdkconfig.h"

#if CONFIG_SPIRAM
#include "esp_psram.h"
#include "esp_private/esp_psram_extram.h"
#endif

static const char *TAG = "psram_diag";

static esp_err_t s_last_init_ret = ESP_ERR_INVALID_STATE;
static esp_err_t s_last_heap_ret = ESP_ERR_INVALID_STATE;
static bool s_heap_added;
static bool s_memtest_ok;

static esp_err_t board_psram_diag_heap_smoke_test(size_t *tested_bytes)
{
    if (tested_bytes) {
        *tested_bytes = 0;
    }

#if !CONFIG_SPIRAM
    return ESP_ERR_NOT_SUPPORTED;
#else
    const size_t test_size = 256 * 1024;
    uint32_t *buf = heap_caps_malloc(test_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_32BIT);
    if (!buf) {
        return ESP_ERR_NO_MEM;
    }

    const size_t words = test_size / sizeof(buf[0]);
    for (size_t i = 0; i < words; ++i) {
        buf[i] = 0xA5A50000u ^ (uint32_t)i;
    }
    for (size_t i = 0; i < words; ++i) {
        if (buf[i] != (0xA5A50000u ^ (uint32_t)i)) {
            heap_caps_free(buf);
            return ESP_FAIL;
        }
    }

    heap_caps_free(buf);
    if (tested_bytes) {
        *tested_bytes = test_size;
    }
    return ESP_OK;
#endif
}

esp_err_t board_psram_diag_init(void)
{
#if !CONFIG_SPIRAM
    s_last_init_ret = ESP_ERR_NOT_SUPPORTED;
    s_last_heap_ret = ESP_ERR_NOT_SUPPORTED;
    return ESP_ERR_NOT_SUPPORTED;
#else
    if (!esp_psram_is_initialized()) {
        s_last_init_ret = esp_psram_init();
        if (s_last_init_ret != ESP_OK) {
            ESP_LOGE(TAG, "esp_psram_init failed: %s", esp_err_to_name(s_last_init_ret));
            return s_last_init_ret;
        }
    } else {
        s_last_init_ret = ESP_OK;
    }

    if (!s_heap_added) {
        // When PSRAM is mapped as normal RAM (e.g. SPIRAM_SPEED_80M without XIP),
        // the startup code already adds it to the heap allocator via
        // CONFIG_SPIRAM_USE_MALLOC. In that case a second manual add returns
        // ESP_FAIL, so detect the already-available heap and skip re-adding.
        if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > 0) {
            s_last_heap_ret = ESP_OK;
            s_heap_added = true;
        } else {
            s_last_heap_ret = esp_psram_extram_add_to_heap_allocator();
            if (s_last_heap_ret != ESP_OK) {
                ESP_LOGE(TAG, "add PSRAM heap failed: %s", esp_err_to_name(s_last_heap_ret));
                return s_last_heap_ret;
            }
            s_heap_added = true;
        }
    } else {
        s_last_heap_ret = ESP_OK;
    }

    size_t tested = 0;
    esp_err_t smoke_ret = board_psram_diag_heap_smoke_test(&tested);
    s_memtest_ok = smoke_ret == ESP_OK;
    ESP_LOGI(TAG, "PSRAM init ok size=%u heap_free=%u smoke=%s tested=%u",
             (unsigned)esp_psram_get_size(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             esp_err_to_name(smoke_ret),
             (unsigned)tested);
    return smoke_ret;
#endif
}

void board_psram_diag_format_status(char *buf, size_t buf_size)
{
    if (!buf || buf_size == 0) {
        return;
    }

#if !CONFIG_SPIRAM
    snprintf(buf, buf_size,
             "compiled=0 initialized=0 heap_added=0 size=0 free=0 largest=0 memtest=0 last_init=%s last_heap=%s",
             esp_err_to_name(s_last_init_ret),
             esp_err_to_name(s_last_heap_ret));
#else
    snprintf(buf, buf_size,
             "compiled=1 initialized=%d heap_added=%d size=%u free=%u largest=%u memtest=%d last_init=%s last_heap=%s",
             esp_psram_is_initialized() ? 1 : 0,
             s_heap_added ? 1 : 0,
             (unsigned)esp_psram_get_size(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
             s_memtest_ok ? 1 : 0,
             esp_err_to_name(s_last_init_ret),
             esp_err_to_name(s_last_heap_ret));
#endif
}
