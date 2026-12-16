#include "sv_debug_usb.h"
#include "debug.h"

#include "slashvibe_key_command.h"
#include "slashvibe_ui_command.h"
#include "slashvibe_debug_command_key.h"
#include "slashvibe_debug_command_ui.h"

#include <string.h>

#include "bsp/display.h"

#include "demo_auto_mode.h"
#include "large_dashboard.h"
#include "motion_demo.h"
#include "slashvibe_dashboard_command_adapter.h"
#include "slashvibe_dashboard_joystick_hold.h"
#include "usb_device_diag.h"
#include "usb_cdc_runtime.h"

#ifndef SLASHVIBE_AURORA_TEST
#define SLASHVIBE_AURORA_TEST 0
#endif
#define USB_INPUT_USES_DASHBOARD (SLASHVIBE_AURORA_TEST || CONFIG_SLASHVIBE_LARGE_DASHBOARD_ENABLE)

static esp_err_t usb_debug_input_lock(uint32_t timeout_ms, void *user_ctx)
{
    (void)user_ctx;
    return bsp_display_lock(timeout_ms);
}

static void usb_debug_input_unlock(void *user_ctx)
{
    (void)user_ctx;
    bsp_display_unlock();
}

static void usb_debug_input_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static void usb_debug_input_before_key(void *user_ctx)
{
    (void)user_ctx;
    demo_auto_mode_stop();
}

static void usb_debug_input_handle_key(uint32_t key, void *user_ctx)
{
    (void)user_ctx;
#if USB_INPUT_USES_DASHBOARD
    if(key == SLASHVIBE_DASHBOARD_KEY_SKIP) {
        (void)large_dashboard_handle_skip();
    } else if(key == SLASHVIBE_DASHBOARD_KEY_HOLD_DOWN) {
        (void)large_dashboard_start_joystick_hold(LV_KEY_DOWN);
    } else if(key == SLASHVIBE_DASHBOARD_KEY_HOLD_UP) {
        (void)large_dashboard_start_joystick_hold(LV_KEY_UP);
    } else if(key == SLASHVIBE_DASHBOARD_KEY_HOLD_STOP) {
        large_dashboard_stop_joystick_hold();
    } else if(key == MOTION_DEMO_KEY_ESCAPE) {
        (void)large_dashboard_handle_key(LV_KEY_ESC);
    } else if(large_dashboard_handle_key(key)) {
        return;
    } else if(key == MOTION_DEMO_KEY_NEXT_PENDING) {
        large_dashboard_focus_next();
    }
#else
    motion_demo_handle_key(key);
#endif
}

static const slashvibe_key_command_io_t usb_debug_input_key_io = {
    .lock = usb_debug_input_lock,
    .unlock = usb_debug_input_unlock,
    .before_key = usb_debug_input_before_key,
    .handle_key = usb_debug_input_handle_key,
    .emit = usb_debug_input_emit,
};

static const slashvibe_ui_command_io_t usb_debug_input_ui_io = {
    .connection_generation = usb_cdc_runtime_request_generation,
    .reply_bound = sv_debug_usb_reply_bound,
    .emit = usb_debug_input_emit,
};

static const slashvibe_ui_command_ops_t usb_debug_input_ui_ops = {
    .dashboard = &slashvibe_large_dashboard_command_ops,
};

esp_err_t sv_dashboard_debug_command(const char *cmd)
{
    static const sv_dashboard_debug_io_t io = {
        .output = {.emit = usb_debug_input_emit},
        .key = &usb_debug_input_key_io,
        .ui = &usb_debug_input_ui_io,
    };
    static const sv_dashboard_debug_ops_t ops = {
        .ui = &usb_debug_input_ui_ops,
    };
    if(strncmp(cmd, "KEY ", 4) == 0) {
        return slashvibe_debug_command_handle_key(cmd + 4, &io, &ops, NULL);
    }
    return slashvibe_debug_command_handle_ui(cmd, &io, &ops, NULL);
}
