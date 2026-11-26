#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_perf_adapters.h"

#include "board_psram_diag.h"
#include "display_blend_accel.h"
#include "display_ppa_srm_diag.h"
#include "fade_bench.h"
#include "usb_device_diag.h"

static void usb_debug_perf_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static esp_err_t usb_debug_perf_fade_start_lvgl(void *user_ctx)
{
    (void)user_ctx;
    return fade_bench_start();
}

static esp_err_t usb_debug_perf_fade_start_fast(void *user_ctx)
{
    (void)user_ctx;
    return fade_bench_start_fast();
}

static esp_err_t usb_debug_perf_fade_start_ppa(void *user_ctx)
{
    (void)user_ctx;
    return fade_bench_start_fast_ppa();
}

static esp_err_t usb_debug_perf_fade_snapshot_set(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    return fade_bench_set_snapshot_enabled(enabled);
}

static void usb_debug_perf_fade_status(char *buf, size_t buf_size, void *user_ctx)
{
    (void)user_ctx;
    fade_bench_format_status(buf, buf_size);
}

static void usb_debug_perf_blend_set_enabled(bool enabled, void *user_ctx)
{
    (void)user_ctx;
    display_blend_accel_set_enabled(enabled);
}

static void usb_debug_perf_blend_status(char *buf, size_t buf_size, void *user_ctx)
{
    (void)user_ctx;
    display_blend_accel_format_status(buf, buf_size);
}

static esp_err_t usb_debug_perf_blend_srm_test(slashvibe_blend_command_emit_cb_t emit, void *user_ctx)
{
    return display_ppa_srm_diag_run(emit, user_ctx);
}

static esp_err_t usb_debug_perf_blend_srm_scan(slashvibe_blend_command_emit_cb_t emit, void *user_ctx)
{
    return display_ppa_srm_diag_scan(emit, user_ctx);
}

static esp_err_t usb_debug_perf_blend_srm_search(slashvibe_blend_command_emit_cb_t emit, void *user_ctx)
{
    return display_ppa_srm_diag_search(emit, user_ctx);
}

static esp_err_t usb_debug_perf_blend_srm_loop(uint32_t iterations,
                                               slashvibe_blend_command_emit_cb_t emit,
                                               void *user_ctx)
{
    return display_ppa_srm_diag_loop(iterations, emit, user_ctx);
}

static esp_err_t usb_debug_perf_blend_srm_stress(uint32_t iterations,
                                                 slashvibe_blend_command_emit_cb_t emit,
                                                 void *user_ctx)
{
    return display_ppa_srm_diag_stress(iterations, emit, user_ctx);
}

static esp_err_t usb_debug_perf_blend_srm_case(const char *args,
                                               slashvibe_blend_command_emit_cb_t emit,
                                               void *user_ctx)
{
    return display_ppa_srm_diag_case(args, emit, user_ctx);
}

static void usb_debug_perf_psram_stage(const char *stage, void *user_ctx)
{
    (void)user_ctx;
    usb_device_diag_set_stage(stage);
}

static esp_err_t usb_debug_perf_psram_init(void *user_ctx)
{
    (void)user_ctx;
    return board_psram_diag_init();
}

static void usb_debug_perf_psram_status(char *buf, size_t buf_size, void *user_ctx)
{
    (void)user_ctx;
    board_psram_diag_format_status(buf, buf_size);
}

const slashvibe_fade_command_io_t usb_debug_perf_fade_io = {
    .emit = usb_debug_perf_emit,
};

const slashvibe_fade_command_ops_t usb_debug_perf_fade_ops = {
    .start_lvgl = usb_debug_perf_fade_start_lvgl,
    .start_fast = usb_debug_perf_fade_start_fast,
    .start_ppa = usb_debug_perf_fade_start_ppa,
    .set_snapshot_enabled = usb_debug_perf_fade_snapshot_set,
    .format_status = usb_debug_perf_fade_status,
};

const slashvibe_blend_command_io_t usb_debug_perf_blend_io = {
    .emit = usb_debug_perf_emit,
};

const slashvibe_blend_command_ops_t usb_debug_perf_blend_ops = {
    .set_enabled = usb_debug_perf_blend_set_enabled,
    .format_status = usb_debug_perf_blend_status,
    .run_srm_test = usb_debug_perf_blend_srm_test,
    .run_srm_scan = usb_debug_perf_blend_srm_scan,
    .run_srm_search = usb_debug_perf_blend_srm_search,
    .run_srm_loop = usb_debug_perf_blend_srm_loop,
    .run_srm_stress = usb_debug_perf_blend_srm_stress,
    .run_srm_case = usb_debug_perf_blend_srm_case,
};

const slashvibe_psram_command_io_t usb_debug_perf_psram_io = {
    .emit = usb_debug_perf_emit,
    .set_stage = usb_debug_perf_psram_stage,
};

const slashvibe_psram_command_ops_t usb_debug_perf_psram_ops = {
    .init = usb_debug_perf_psram_init,
    .format_status = usb_debug_perf_psram_status,
};
