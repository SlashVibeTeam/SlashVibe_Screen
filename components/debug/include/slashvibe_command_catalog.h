#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLASHVIBE_COMMAND_CATEGORY_DEVICE = 0,
    SLASHVIBE_COMMAND_CATEGORY_HOSTLINK,
    SLASHVIBE_COMMAND_CATEGORY_UI,
    SLASHVIBE_COMMAND_CATEGORY_VOICE,
    SLASHVIBE_COMMAND_CATEGORY_RUNTIME,
    SLASHVIBE_COMMAND_CATEGORY_DIAGNOSTIC,
    SLASHVIBE_COMMAND_CATEGORY_UPDATE,
} slashvibe_command_category_t;

typedef enum {
    SLASHVIBE_COMMAND_AVAILABLE_BOOT = 1U << 0,
    SLASHVIBE_COMMAND_AVAILABLE_NORMAL = 1U << 1,
    SLASHVIBE_COMMAND_AVAILABLE_OTA = 1U << 2,
    SLASHVIBE_COMMAND_AVAILABLE_DISPLAY_PAUSED = 1U << 3,
} slashvibe_command_availability_t;

typedef struct {
    const char *prefix;
    const char *summary;
    slashvibe_command_category_t category;
    uint32_t availability;
    bool stable_host_control;
} slashvibe_command_catalog_entry_t;

const slashvibe_command_catalog_entry_t *slashvibe_command_catalog_entries(size_t *out_count);
const char *slashvibe_command_category_name(slashvibe_command_category_t category);
const char *slashvibe_command_catalog_help_line(void);

#ifdef __cplusplus
}
#endif
