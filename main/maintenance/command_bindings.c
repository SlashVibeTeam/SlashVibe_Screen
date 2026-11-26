#include "sv_debug_usb.h"
#if SV_V6_SMOKE
#include "sv_smoke_runner.h"
#endif
#include "bsp/usb_device.h"
#include "maintenance/command_bindings.h"
#include "sv_app.h"

#include <string.h>
#include "sv_debug_graphics.h"
#include "board_profile.h"
#include "slashvibe_debug_command.h"
#include "slashvibe_command_parse.h"
#include "slashvibe_debug_command_output.h"
#include "slashvibe_main_command.h"
#include "slashvibe_lcd_command.h"
#include "slashvibe_hall_command.h"
#include "slashvibe_led_command.h"
#include "slashvibe_tx_usb_command.h"
#include "usb_debug_aurora_adapter.h"
#include "maintenance/adapters/usb_debug_basic_adapters.h"
#include "maintenance/adapters/usb_debug_demo_adapters.h"
#include "maintenance/adapters/usb_debug_input_adapters.h"
#include "maintenance/adapters/usb_debug_lcd_adapters.h"
#include "maintenance/adapters/usb_debug_lcd_start_adapters.h"
#include "maintenance/adapters/usb_debug_main_lcd_adapters.h"
#include "maintenance/adapters/usb_debug_main_start_adapters.h"
#include "maintenance/adapters/usb_debug_main_video_adapters.h"
#include "maintenance/adapters/usb_debug_perf_adapters.h"
#include "maintenance/adapters/usb_debug_raw_adapters.h"
#include "usb_device_diag.h"
#include "usb_cdc_runtime.h"
#include "sv_hostlink_capture.h"

static const slashvibe_main_command_io_t s_usb_debug_main_io = {
    .start = &usb_debug_main_start_io,
    .raw = &usb_debug_raw_display_io,
    .demo = &usb_debug_demo_main_io,
    .video = &usb_debug_main_video_io,
    .runtime = &usb_debug_main_lcd_io,
};

static const slashvibe_main_command_ops_t s_usb_debug_main_ops = {
    .start = &usb_debug_main_start_ops,
    .raw = &usb_debug_raw_main_ops,
    .demo = &usb_debug_demo_main_ops,
    .video = &usb_debug_main_video_ops,
    .runtime = &usb_debug_main_lcd_ops,
};

static const slashvibe_lcd_command_io_t s_usb_debug_lcd_io = {
    .start = &usb_debug_lcd_start_io,
    .gpio = &usb_debug_lcd_gpio_io,
    .spi = &usb_debug_lcd_spi_io,
    .raw = &usb_debug_raw_display_io,
    .runtime = &usb_debug_lcd_runtime_io,
};

static const slashvibe_lcd_command_ops_t s_usb_debug_lcd_ops = {
    .start = &usb_debug_lcd_start_ops,
    .gpio = &usb_debug_lcd_gpio_ops,
    .spi = &usb_debug_lcd_spi_ops,
    .raw = &usb_debug_raw_lcd_ops,
    .runtime = &usb_debug_lcd_runtime_ops,
};

static void usb_debug_command_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static esp_err_t usb_debug_hall_reply(const char *line, uint32_t generation,
                                      void *context)
{
    (void)context;
    return sv_debug_usb_reply_bound(line, generation, 0);
}

static const slashvibe_debug_command_io_t s_usb_debug_command_io = {
    .emit = usb_debug_command_emit,
    .hall_reply = usb_debug_hall_reply,
};

static esp_err_t selected_app_command(const char *command)
{
    if(sv_selected_app.debug_command != NULL) {
        return sv_selected_app.debug_command(command);
    }
    sv_debug_usb_reply("SVDBG:UNSUPPORTED application UI command");
    return ESP_ERR_NOT_SUPPORTED;
}

static bool blend_uses_ui(const char *command)
{
    if(!command) return false;
    while(*command == ' ') ++command;
    bool enabled;
    return slashvibe_command_token_equals(command, "STATUS") || slashvibe_command_parse_bool(command, &enabled);
}
static esp_err_t blend_on_ui(const char *command, sv_debug_graphics_emit_t emit, void *reply_context)
{
    const slashvibe_blend_command_io_t io = {.emit = emit};
    return slashvibe_blend_command_handle(command, &io, &usb_debug_perf_blend_ops, reply_context);
}
static esp_err_t fade_on_ui(const char *command, sv_debug_graphics_emit_t emit, void *reply_context)
{
    const slashvibe_fade_command_io_t io = {.emit = emit};
    return slashvibe_fade_command_handle(command, &io, &usb_debug_perf_fade_ops, reply_context);
}
static esp_err_t demo_on_ui(const char *command, sv_debug_graphics_emit_t emit, void *reply_context)
{
    const slashvibe_main_demo_command_io_t io = {.emit = emit};
    return slashvibe_main_demo_command_handle(command, &io, &usb_debug_demo_main_ops, reply_context);
}
#if SLASHVIBE_AURORA_TEST
static esp_err_t aurora_on_ui(const char *command, sv_debug_graphics_emit_t emit, void *reply_context)
{
    const char *arg = strcmp(command, "AURORA") == 0 ? "STATUS" : command + 7;
    usb_debug_aurora_reply_t reply = {.emit = emit, .context = reply_context};
    esp_err_t result = slashvibe_aurora_command_handle(arg, &usb_debug_aurora_adapter_io,
                                                       &usb_debug_aurora_adapter_ops, &reply);
    if(result != ESP_OK) {
        const slashvibe_debug_command_io_t io = {.emit = emit};
        slashvibe_debug_command_emit_module_result("AURORA", result, &io, reply_context);
    }
    return result;
}
#endif
/* This is just a wiring; command recognition is left to debug, with the page and semantics reserved for the selected application. */
static esp_err_t execute_command(sv_debug_command_kind_t kind, const char *command,
                                  const slashvibe_debug_command_io_t *io, void *context)
{
    switch(kind) {
    case SV_DEBUG_DEVICE:
        return slashvibe_device_command_handle(command, &usb_debug_basic_device_io,
                                               &usb_debug_basic_device_ops, context);
    case SV_DEBUG_HOSTLINK:
        return slashvibe_hostlink_command_handle(command, &usb_debug_basic_hostlink_io,
                                               &usb_debug_basic_hostlink_ops, context);
    case SV_DEBUG_BOOT:
        return slashvibe_boot_command_handle(command, &usb_debug_basic_boot_io,
                                               &usb_debug_basic_boot_ops, context);
    case SV_DEBUG_BEEP:
        return slashvibe_beep_command_handle(command, &usb_debug_basic_beep_io,
                                               &usb_debug_basic_beep_ops, context);
    case SV_DEBUG_PSRAM:
        return slashvibe_psram_command_handle(command, &usb_debug_perf_psram_io,
                                               &usb_debug_perf_psram_ops, context);
    case SV_DEBUG_BLEND:
        if(blend_uses_ui(command)) return sv_debug_graphics_execute("BLEND", blend_on_ui, command);
        return slashvibe_blend_command_handle(command, &usb_debug_perf_blend_io,
                                               &usb_debug_perf_blend_ops, context);
    case SV_DEBUG_FADE:
        return sv_debug_graphics_execute("FADE", fade_on_ui, command);
    case SV_DEBUG_RESTART:
        return slashvibe_restart_command_handle(command, &usb_debug_basic_restart_io,
                                               &usb_debug_basic_restart_ops, context);
    case SV_DEBUG_MAIN: {
        const char *arg = command;
        while(*arg == ' ') ++arg;
        if(strncmp(arg, "DEMO", 4) == 0) return sv_debug_graphics_execute("MAIN", demo_on_ui, arg);
        return slashvibe_main_command_handle(command, SLASHVIBE_MAIN_LCD_DEFAULT_START_PROFILE,
                                               &s_usb_debug_main_io, &s_usb_debug_main_ops, context);
    }
    case SV_DEBUG_LCD:
        return slashvibe_lcd_command_handle(command, &s_usb_debug_lcd_io,
                                              &s_usb_debug_lcd_ops, context);
    case SV_DEBUG_HALL:
        return slashvibe_hall_command_run(command, io, context);
    case SV_DEBUG_LED:
        return slashvibe_led_command_run(command, io, context);
    case SV_DEBUG_TXUSB:
        return slashvibe_tx_usb_command_run(command, io, context);
    case SV_DEBUG_APPLICATION:
        return selected_app_command(command);
    case SV_DEBUG_HELP:
        return slashvibe_help_command_handle(command, &usb_debug_basic_help_io, context);
    case SV_DEBUG_AURORA: {
#if SLASHVIBE_AURORA_TEST
        return sv_debug_graphics_execute("AURORA", aurora_on_ui, command);
#else
        return ESP_ERR_NOT_SUPPORTED;
#endif
    }
    }
    return ESP_ERR_NOT_SUPPORTED;
}

static const slashvibe_debug_command_ops_t s_usb_debug_command_ops = {
    .execute = execute_command,
    .aurora_enabled = SLASHVIBE_AURORA_TEST,
};

void usb_debug_command_adapter_process_line(const char *line)
{
#if SV_V6_SMOKE
    if(sv_smoke_process_command(line)) return;
#endif
    if(usb_debug_input_action_process(line)) {
        return;
    }
    (void)slashvibe_debug_command_handle(line,
                                         &s_usb_debug_command_io,
                                         &s_usb_debug_command_ops,
                                         NULL);
}
