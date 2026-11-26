#include "sv_debug_usb.h"
#include "maintenance/adapters/usb_debug_demo_adapters.h"

#include "demo_auto_mode.h"
#include "usb_device_diag.h"

static void usb_debug_demo_emit(const char *line, void *user_ctx)
{
    (void)user_ctx;
    sv_debug_usb_reply(line);
}

static void usb_debug_demo_start(void *user_ctx)
{
    (void)user_ctx;
    demo_auto_mode_start();
}

static void usb_debug_demo_stop(void *user_ctx)
{
    (void)user_ctx;
    demo_auto_mode_stop();
}

static bool usb_debug_demo_is_running(void *user_ctx)
{
    (void)user_ctx;
    return demo_auto_mode_is_running();
}

static void usb_debug_demo_force_update(void *user_ctx)
{
    (void)user_ctx;
    demo_auto_mode_force_update();
}

const slashvibe_main_demo_command_io_t usb_debug_demo_main_io = {
    .emit = usb_debug_demo_emit,
};

const slashvibe_main_demo_command_ops_t usb_debug_demo_main_ops = {
    .start = usb_debug_demo_start,
    .stop = usb_debug_demo_stop,
    .is_running = usb_debug_demo_is_running,
    .force_update = usb_debug_demo_force_update,
};
