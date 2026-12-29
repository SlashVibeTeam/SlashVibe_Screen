#include "slashvibe_command_catalog.h"

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#define AVAIL_ALWAYS \
    (SLASHVIBE_COMMAND_AVAILABLE_BOOT | SLASHVIBE_COMMAND_AVAILABLE_NORMAL | \
     SLASHVIBE_COMMAND_AVAILABLE_OTA | SLASHVIBE_COMMAND_AVAILABLE_DISPLAY_PAUSED)
#define AVAIL_DISPLAY \
    (SLASHVIBE_COMMAND_AVAILABLE_NORMAL | SLASHVIBE_COMMAND_AVAILABLE_DISPLAY_PAUSED)
#define AVAIL_RUNTIME \
    (SLASHVIBE_COMMAND_AVAILABLE_BOOT | SLASHVIBE_COMMAND_AVAILABLE_NORMAL | \
     SLASHVIBE_COMMAND_AVAILABLE_DISPLAY_PAUSED)

static const char *const HELP_LINE =
    "SVDBG:HELP ID STATUS [OTA|HEAP|AUDIO|DISPLAY|SETTINGS|POGO] HEALTH HOSTLINK STATUS BOOT [TIMELINE] BEEP LED STATUS|0|1 [request:1..4294967295]"
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
    " HALL QUERY|LED <0|1>"
    " TXUSB STATUS|PING|QUERY|TEST|PAIR|PAIR_STATUS|DIAG"
#if CONFIG_DEBUG_LOG_ENABLE || CONFIG_SLASHVIBE_TX_USB_LOG_READ
    "|LOG"
#endif
#else
    " HALL QUERY|START [0..3290]|CANCEL|RANGE <1..3290>|STREAM <0|1>|LED <0|1>|SAMPLE"
    " TXUSB STATUS|PING|QUERY|TEST|PAIR|PAIR_STATUS|DIAG|SHIP_QUERY|SHIP_ARM|SHIP_CANCEL|SHIP_STATUS"
#endif
    " ACTION <UP|DOWN|LEFT|RIGHT|ENTER|STOP|STATUS> KEY <UP|DOWN|LEFT|RIGHT|ENTER|ADD|DELETE|STATUS|NEXT|APPROVE|REJECT|ESCAPE> UI HELP|STATUS|PAGE|SCROLL|FOCUS|DETAIL AURORA HELP|STATUS|PRESET|LAYOUT|SURFACE|WAKE|AUTO|AMP|SPEED|BRIGHT|HUE|AUDIO|LEVEL|RESET BLEND STATUS|ON|OFF FADE START|LVGL|FAST|PPA|STATUS|SNAPSHOT ON|SNAPSHOT OFF RESTART PSRAM STATUS PSRAM INIT MAIN START [TXT|TXT888|TXT1000|TXT8881000|TXTLOW|TXTLOW1000|TXT1LANE|TXTALT|TXTALT1000|TXTCMD|TXTCMD888|CMDPI|CMDPI888|CMDPISEQ|CMDPISEQ888|LCDTEST|LCDTEST888|LCDTEST500|LCDTEST888500|LCDTEST-HS|CMD|CMDTEST] MAIN STATUS MAIN DSI MAIN BRIGHTNESS <20..100> MAIN PATTERN <color|red|green|blue|white|black|checker> MAIN DPI <vertical|horizontal|ber|none> MAIN VMODE <BURST|PULSE|EVENT> MAIN STREAM ON/OFF MAIN TEST ON/OFF MAIN BL 0/1 MAIN RST 0/1 MAIN DISP ON/OFF MAIN RAW <cmd_hex> [data_hex] MAIN READ <cmd_hex> [len] MAIN KICK";

static const slashvibe_command_catalog_entry_t COMMANDS[] = {
    {
        .prefix = "LED",
        .summary = "Set the P4 onboard LED and read back its GPIO state (off after reboot)",
        .category = SLASHVIBE_COMMAND_CATEGORY_DEVICE,
        .availability = AVAIL_DISPLAY,
        .stable_host_control = false,
    },
    {
        .prefix = "HALL",
#if CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
        .summary = "Query or toggle the TX LED for older Mac apps",
#else
        .summary = "TX Hall v2 settings, legacy cancel and complete telemetry snapshot",
#endif
        .category = SLASHVIBE_COMMAND_CATEGORY_DEVICE,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "ID",
        .summary = "Device identity",
        .category = SLASHVIBE_COMMAND_CATEGORY_DEVICE,
        .availability = AVAIL_ALWAYS,
        .stable_host_control = true,
    },
    {
        .prefix = "STATUS",
        .summary = "Basic status or the explicitly selected diagnostic group",
        .category = SLASHVIBE_COMMAND_CATEGORY_DEVICE,
        .availability = AVAIL_ALWAYS,
        .stable_host_control = true,
    },
    {
        .prefix = "HEALTH",
        .summary = "Device health summary",
        .category = SLASHVIBE_COMMAND_CATEGORY_DEVICE,
        .availability = AVAIL_ALWAYS,
        .stable_host_control = true,
    },
    {
        .prefix = "HOSTLINK",
        .summary = "HostLink card diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_HOSTLINK,
        .availability = AVAIL_ALWAYS,
        .stable_host_control = true,
    },
    {
        .prefix = "UI",
        .summary = "Dashboard page, focus, scroll, and detail controls",
        .category = SLASHVIBE_COMMAND_CATEGORY_UI,
        .availability = AVAIL_DISPLAY,
        .stable_host_control = true,
    },
    {
        .prefix = "AURORA",
        .summary = "Voice-listening Aurora overlay controls",
        .category = SLASHVIBE_COMMAND_CATEGORY_VOICE,
        .availability = AVAIL_DISPLAY,
        .stable_host_control = true,
    },
    {
        .prefix = "KEY",
        .summary = "Keyboard-style dashboard control",
        .category = SLASHVIBE_COMMAND_CATEGORY_UI,
        .availability = AVAIL_DISPLAY,
        .stable_host_control = true,
    },
    {
        .prefix = "ACTION",
        .summary = "Physical action-input ingress diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_DIAGNOSTIC,
        .availability = AVAIL_DISPLAY,
        .stable_host_control = false,
    },
    {
        .prefix = "BLEND",
        .summary = "Blend/PPA runtime diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_RUNTIME,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "FADE",
        .summary = "Fade and fullscreen refresh diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_RUNTIME,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "MAIN",
        .summary = "Main display runtime and raw display diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_RUNTIME,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "LCD",
        .summary = "Secondary LCD runtime diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_RUNTIME,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "BOOT",
        .summary = "Boot diagnostics and on-demand timeline",
        .category = SLASHVIBE_COMMAND_CATEGORY_DIAGNOSTIC,
        .availability = AVAIL_ALWAYS,
        .stable_host_control = false,
    },
    {
        .prefix = "BEEP",
        .summary = "Audio/beep diagnostic trigger",
        .category = SLASHVIBE_COMMAND_CATEGORY_DIAGNOSTIC,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "TXUSB",
        .summary = "Direct TX USB maintenance and OTA diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_UPDATE,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "PSRAM",
        .summary = "PSRAM diagnostics",
        .category = SLASHVIBE_COMMAND_CATEGORY_DIAGNOSTIC,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "RESTART",
        .summary = "Restart device",
        .category = SLASHVIBE_COMMAND_CATEGORY_RUNTIME,
        .availability = AVAIL_RUNTIME,
        .stable_host_control = false,
    },
    {
        .prefix = "HELP",
        .summary = "Command help",
        .category = SLASHVIBE_COMMAND_CATEGORY_DEVICE,
        .availability = AVAIL_ALWAYS,
        .stable_host_control = true,
    },
};

const slashvibe_command_catalog_entry_t *slashvibe_command_catalog_entries(size_t *out_count)
{
    if(out_count != NULL) {
        *out_count = sizeof(COMMANDS) / sizeof(COMMANDS[0]);
    }
    return COMMANDS;
}

const char *slashvibe_command_category_name(slashvibe_command_category_t category)
{
    switch(category) {
    case SLASHVIBE_COMMAND_CATEGORY_DEVICE:
        return "device";
    case SLASHVIBE_COMMAND_CATEGORY_HOSTLINK:
        return "hostlink";
    case SLASHVIBE_COMMAND_CATEGORY_UI:
        return "ui";
    case SLASHVIBE_COMMAND_CATEGORY_VOICE:
        return "voice";
    case SLASHVIBE_COMMAND_CATEGORY_RUNTIME:
        return "runtime";
    case SLASHVIBE_COMMAND_CATEGORY_DIAGNOSTIC:
        return "diagnostic";
    case SLASHVIBE_COMMAND_CATEGORY_UPDATE:
        return "update";
    default:
        return "unknown";
    }
}

const char *slashvibe_command_catalog_help_line(void)
{
    return HELP_LINE;
}
