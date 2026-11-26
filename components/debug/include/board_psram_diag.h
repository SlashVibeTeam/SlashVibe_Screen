#pragma once

#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Ensure that the caller executes serially; use the PSRAM managed by the SDK, and only recycle the buffer for this self-check.
 * Do not disable the global memory or clear the system heap. The state format and existing initialization checks remain intact. */
esp_err_t board_psram_diag_init(void);
void board_psram_diag_format_status(char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif
