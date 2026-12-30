#pragma once

#include <stddef.h>
#include <stdint.h>

/* Device screens of real SlashVibe plugins, 400 x 240 Baseline JPEG (half of
 * the 800 x 480 logical frame). See README.md for their source. */
typedef struct {
    const char *name;
    const uint8_t *jpeg;
    size_t size;
} sv_sim_plugin_preview_t;

extern const sv_sim_plugin_preview_t sv_sim_plugin_previews[];
extern const size_t sv_sim_plugin_preview_count;
