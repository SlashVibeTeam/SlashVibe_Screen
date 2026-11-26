#ifndef DISPLAY_PPA_SRM_DIAG_H
#define DISPLAY_PPA_SRM_DIAG_H

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Maintain serial execution by the caller, with the emit phase synchronized for text consumption; no time-consuming stress testing is performed within UI tasks.
 * Continue with the existing strategies for iteration limits, wait times, and DMA resource failure handling; do not modify the LVGL object. */
typedef void (*display_ppa_srm_diag_emit_cb_t)(const char *line, void *user_ctx);

esp_err_t display_ppa_srm_diag_run(display_ppa_srm_diag_emit_cb_t emit, void *user_ctx);
esp_err_t display_ppa_srm_diag_scan(display_ppa_srm_diag_emit_cb_t emit, void *user_ctx);
esp_err_t display_ppa_srm_diag_search(display_ppa_srm_diag_emit_cb_t emit, void *user_ctx);
esp_err_t display_ppa_srm_diag_loop(uint32_t iterations, display_ppa_srm_diag_emit_cb_t emit, void *user_ctx);
esp_err_t display_ppa_srm_diag_stress(uint32_t iterations, display_ppa_srm_diag_emit_cb_t emit, void *user_ctx);
esp_err_t display_ppa_srm_diag_case(const char *args,
                                    display_ppa_srm_diag_emit_cb_t emit,
                                    void *user_ctx);

#ifdef __cplusplus
}
#endif

#endif
