#include "slashvibe_dashboard_command_debug.h"

#include "slashvibe_command_parse.h"
#include "slashvibe_dashboard_command_output.h"
#include "slashvibe_perf_tools.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
#include "slashvibe_parallel_draw.h"
#endif

static void emit_perf_status(const slashvibe_dashboard_command_io_t *io, void *user_ctx)
{
    char line[448];
    sv_perf_overlay_format_status(line, sizeof(line));
    slashvibe_dashboard_command_emit(io, user_ctx, line);
}

esp_err_t slashvibe_dashboard_command_handle_debug(const char *value,
                                                   const slashvibe_dashboard_command_io_t *io,
                                                   void *user_ctx)
{
    if(value == NULL || slashvibe_command_token_equals(value, "STATUS")) {
        emit_perf_status(io, user_ctx);
        return ESP_OK;
    }

#if CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE
    const char *column_value = slashvibe_command_prefixed_value(value, "COLUMNS ");
    if(column_value != NULL) {
        bool enabled;
        if(!slashvibe_command_parse_bool(column_value, &enabled) ||
           !sv_parallel_draw_set_columns(enabled)) return ESP_ERR_INVALID_ARG;
        return ESP_OK;
    }
    const char *tile_value = slashvibe_command_prefixed_value(value, "TILES ");
    if(tile_value != NULL) {
        int32_t count;
        if(!slashvibe_command_parse_i32(tile_value, &count) || count < 1 ||
           !sv_parallel_draw_set_tiles((uint32_t)count)) return ESP_ERR_INVALID_ARG;
        return ESP_OK;
    }
#endif

    const char *fps_value = slashvibe_command_prefixed_value(value, "FPS ");
    if(fps_value == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if(slashvibe_command_token_equals(fps_value, "STATUS")) {
        emit_perf_status(io, user_ctx);
        return ESP_OK;
    }

    if(slashvibe_command_token_equals(fps_value, "TOGGLE")) {
        sv_perf_overlay_toggle();
        emit_perf_status(io, user_ctx);
        return ESP_OK;
    }

    bool enabled = false;
    if(!slashvibe_command_parse_bool(fps_value, &enabled)) {
        return ESP_ERR_INVALID_ARG;
    }

    sv_perf_overlay_set_enabled(enabled);
    emit_perf_status(io, user_ctx);
    return ESP_OK;
}
