#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* plugin-switcher-v1 on address 1: the host's plugin catalog (0x2C), plugin
 * thumbnails (0x2D) and the Screen's switcher events (0x2E). See
 * docs/development/cross_device_protocol.md, Plugin switcher. */

#define SLASHVIBE_HOSTLINK_PLUGIN_MAX 24U
#define SLASHVIBE_HOSTLINK_PLUGIN_NAME_MAX 48U
#define SLASHVIBE_HOSTLINK_PLUGIN_FLAG_CANNOT_START 0x01U
#define SLASHVIBE_HOSTLINK_PLUGIN_CLOCK_UNKNOWN 0xFFFFU
#define SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_SIDE 224U
#define SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_BYTES \
    (SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_SIDE * SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_SIDE * 2U)

typedef struct {
    uint32_t id;
    uint8_t flags;
    char name[SLASHVIBE_HOSTLINK_PLUGIN_NAME_MAX + 1U];
} slashvibe_hostlink_plugin_t;

typedef struct {
    uint32_t revision;
    /* Source the host has on screen: 0 for Agent Monitor or a plugin ID. */
    uint32_t shown_id;
    /* Host local minutes since midnight, or SLASHVIBE_HOSTLINK_PLUGIN_CLOCK_UNKNOWN. */
    uint16_t clock_minutes;
    uint8_t count;
    slashvibe_hostlink_plugin_t plugins[SLASHVIBE_HOSTLINK_PLUGIN_MAX];
} slashvibe_hostlink_plugin_catalog_t;

/* Any task. Copies the catalog of the bound session, with the clock advanced
 * to now. Returns false when the session has not sent one. */
bool slashvibe_hostlink_plugin_catalog_read(slashvibe_hostlink_plugin_catalog_t *out);

/* Any task; waits at most 20 ms for the store. When the newest complete
 * thumbnail of id differs from *inout_serial, copies its 224 rows of 448
 * bytes (RGB565 little-endian) into dst at stride bytes per row, updates
 * *inout_serial and returns true. Otherwise returns false and leaves dst. */
bool slashvibe_hostlink_plugin_thumbnail_copy(uint32_t id, uint32_t *inout_serial,
                                              uint8_t *dst, size_t stride);

/* Any task. Queues a 0x2E event for the bound session; the HostLink worker
 * sends it once, without ACK. Returns false when no session is bound or the
 * small queue is full. */
bool slashvibe_hostlink_plugin_switcher_event(uint8_t event, uint32_t catalog_revision,
                                              uint32_t id);

#ifdef __cplusplus
}
#endif
