#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*slashvibe_blend_command_emit_cb_t)(const char *line, void *user_ctx);
typedef void (*slashvibe_blend_command_bool_cb_t)(bool enabled, void *user_ctx);
typedef void (*slashvibe_blend_command_status_cb_t)(char *buf, size_t buf_size, void *user_ctx);
typedef esp_err_t (*slashvibe_blend_command_srm_test_cb_t)(slashvibe_blend_command_emit_cb_t emit,
                                                           void *user_ctx);
typedef esp_err_t (*slashvibe_blend_command_srm_loop_cb_t)(uint32_t iterations,
                                                           slashvibe_blend_command_emit_cb_t emit,
                                                           void *user_ctx);
typedef esp_err_t (*slashvibe_blend_command_srm_case_cb_t)(const char *args,
                                                           slashvibe_blend_command_emit_cb_t emit,
                                                           void *user_ctx);

typedef struct {
    slashvibe_blend_command_emit_cb_t emit;
} slashvibe_blend_command_io_t;

typedef struct {
    slashvibe_blend_command_bool_cb_t set_enabled;
    slashvibe_blend_command_status_cb_t format_status;
    slashvibe_blend_command_srm_test_cb_t run_srm_test;
    slashvibe_blend_command_srm_test_cb_t run_srm_scan;
    slashvibe_blend_command_srm_test_cb_t run_srm_search;
    slashvibe_blend_command_srm_loop_cb_t run_srm_loop;
    slashvibe_blend_command_srm_loop_cb_t run_srm_stress;
    slashvibe_blend_command_srm_case_cb_t run_srm_case;
} slashvibe_blend_command_ops_t;

esp_err_t slashvibe_blend_command_handle(const char *arg,
                                         const slashvibe_blend_command_io_t *io,
                                         const slashvibe_blend_command_ops_t *ops,
                                         void *user_ctx);

#ifdef __cplusplus
}
#endif
