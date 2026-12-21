#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_hostlink_plugins.h"

/* plugin-switcher-v1 frame codecs. Pure functions with no locking or I/O,
 * shared by the HostLink runtime and host tests. Frames start at the type
 * byte. */

#define SLASHVIBE_PLUGIN_SWITCHER_VERSION 1U
#define SLASHVIBE_PLUGIN_CATALOG_HEADER_SIZE 14U
#define SLASHVIBE_PLUGIN_THUMBNAIL_HEADER_SIZE 14U
#define SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES 2048U
#define SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS \
    (SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_BYTES / SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES)
#define SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE 11U

/* Validates a whole 0x2C frame and writes *out only when it is valid. */
bool slashvibe_plugin_catalog_parse(const uint8_t *frame, size_t size,
                                    slashvibe_hostlink_plugin_catalog_t *out);

typedef struct {
    bool active;
    uint32_t id;
    uint32_t serial;
    uint16_t next_index;
} slashvibe_plugin_thumbnail_assembly_t;

typedef enum {
    SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED = 0,
    SLASHVIBE_PLUGIN_THUMBNAIL_PARTIAL,
    SLASHVIBE_PLUGIN_THUMBNAIL_COMPLETE,
} slashvibe_plugin_thumbnail_result_t;

/* Reads the plugin ID of a 0x2D frame. Returns false for a short frame. */
bool slashvibe_plugin_thumbnail_id(const uint8_t *frame, size_t size, uint32_t *out_id);
/* Adds one 0x2D fragment to image (SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_BYTES).
 * Index 0 starts a new image. A malformed or out-of-order fragment abandons
 * the partial image. COMPLETE leaves the assembly inactive. */
slashvibe_plugin_thumbnail_result_t slashvibe_plugin_thumbnail_accept(
    slashvibe_plugin_thumbnail_assembly_t *assembly,
    const uint8_t *frame, size_t size, uint8_t *image);

/* Writes the 11-byte 0x2E event. */
void slashvibe_plugin_switcher_event_encode(uint8_t out[SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE],
                                            uint8_t event, uint32_t catalog_revision,
                                            uint32_t id);
