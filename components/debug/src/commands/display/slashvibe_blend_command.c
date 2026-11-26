#include "slashvibe_blend_command.h"

#include "slashvibe_command_parse.h"
#include "slashvibe_blend_command_output.h"

static const char *slashvibe_blend_command_after_token(const char *arg, const char *token)
{
    const char *value = slashvibe_command_prefixed_value(arg, token);
    if(value == NULL) {
        return NULL;
    }
    if(*value == '\0') {
        return value;
    }
    if(*value != ' ') {
        return NULL;
    }
    while(*value == ' ') {
        value++;
    }
    return value;
}

esp_err_t slashvibe_blend_command_handle(const char *arg,
                                         const slashvibe_blend_command_io_t *io,
                                         const slashvibe_blend_command_ops_t *ops,
                                         void *user_ctx)
{
    if(arg == NULL) {
        arg = "";
    }
    while(*arg == ' ') {
        arg++;
    }

    if(slashvibe_command_token_equals(arg, "STATUS")) {
        return slashvibe_blend_command_emit_status(ops, io, user_ctx);
    }
    if(slashvibe_command_token_equals(arg, "SRMTEST")) {
        if(ops == NULL || ops->run_srm_test == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        return ops->run_srm_test(io != NULL ? io->emit : NULL, user_ctx);
    }
    if(slashvibe_command_token_equals(arg, "SRMSCAN")) {
        if(ops == NULL || ops->run_srm_scan == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        return ops->run_srm_scan(io != NULL ? io->emit : NULL, user_ctx);
    }
    if(slashvibe_command_token_equals(arg, "SRMSEARCH")) {
        if(ops == NULL || ops->run_srm_search == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        return ops->run_srm_search(io != NULL ? io->emit : NULL, user_ctx);
    }

    const char *case_arg = slashvibe_blend_command_after_token(arg, "SRMCASE");
    if(case_arg != NULL) {
        if(ops == NULL || ops->run_srm_case == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        return ops->run_srm_case(case_arg, io != NULL ? io->emit : NULL, user_ctx);
    }

    const char *loop_arg = slashvibe_blend_command_after_token(arg, "SRMLOOP");
    if(loop_arg != NULL) {
        if(ops == NULL || ops->run_srm_loop == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        uint32_t iterations = 0;
        if(*loop_arg != '\0') {
            int32_t parsed_iterations = 0;
            if(!slashvibe_command_parse_i32(loop_arg, &parsed_iterations) || parsed_iterations < 0) {
                return ESP_ERR_INVALID_ARG;
            }
            iterations = (uint32_t)parsed_iterations;
        }
        return ops->run_srm_loop(iterations, io != NULL ? io->emit : NULL, user_ctx);
    }

    const char *stress_arg = slashvibe_blend_command_after_token(arg, "SRMSTRESS");
    if(stress_arg != NULL) {
        if(ops == NULL || ops->run_srm_stress == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        uint32_t iterations = 0;
        if(*stress_arg != '\0') {
            int32_t parsed_iterations = 0;
            if(!slashvibe_command_parse_i32(stress_arg, &parsed_iterations) || parsed_iterations < 0) {
                return ESP_ERR_INVALID_ARG;
            }
            iterations = (uint32_t)parsed_iterations;
        }
        return ops->run_srm_stress(iterations, io != NULL ? io->emit : NULL, user_ctx);
    }

    bool enabled = false;
    if(slashvibe_command_parse_bool(arg, &enabled)) {
        if(ops == NULL || ops->set_enabled == NULL) {
            return ESP_ERR_INVALID_ARG;
        }
        ops->set_enabled(enabled, user_ctx);
        slashvibe_blend_command_emit_enabled(io, user_ctx, enabled);
        return ESP_OK;
    }

    return slashvibe_blend_command_unknown(arg, io, user_ctx);
}
