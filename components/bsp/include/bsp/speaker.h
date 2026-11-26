#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool ready;
    bool playing;
    uint64_t active_session;
    esp_err_t last_error;
} sv_speaker_status_t;

/* V6 board owner initializes before UI allocations. Reserves DMA with amp muted.
 * Calls are task-context only. Busy lifecycle operations return ESP_ERR_NOT_FINISHED. */
esp_err_t sv_speaker_init(void);
esp_err_t sv_speaker_deinit(void);
esp_err_t sv_speaker_status(sv_speaker_status_t *out);

#ifdef __cplusplus
}
#endif
