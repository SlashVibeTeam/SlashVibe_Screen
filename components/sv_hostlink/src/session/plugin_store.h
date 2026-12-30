#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slashvibe_hostlink_plugins.h"

/* Plugin catalog and thumbnails of one bound session, written by the CDC
 * reader and read by the UI task. One mutex guards the store; thumbnails
 * live in PSRAM, one per listed plugin plus one assembly buffer. A session
 * key (session ID and generation) scopes every entry; a read or a frame
 * under another key sees nothing. */

typedef struct {
    uint64_t session_id;
    uint32_t generation;
} sv_plugin_store_key_t;

/* Once, before the CDC reader starts. */
bool sv_plugin_store_init(void);
/* CDC reader. Replaces the catalog for key; drops thumbnails of plugins no
 * longer listed or of another session. Returns true and the revision when
 * the frame was valid and stored. */
bool sv_plugin_store_receive_catalog(const uint8_t *frame, size_t size,
                                     sv_plugin_store_key_t key, uint32_t now_ms,
                                     uint32_t *out_revision);
/* CDC reader. Assembles a thumbnail of a listed plugin. */
void sv_plugin_store_receive_thumbnail(const uint8_t *frame, size_t size,
                                       sv_plugin_store_key_t key);
bool sv_plugin_store_read_catalog(slashvibe_hostlink_plugin_catalog_t *out,
                                  sv_plugin_store_key_t key, uint32_t now_ms);
bool sv_plugin_store_copy_thumbnail(uint32_t id, uint32_t *inout_serial, uint8_t *dst,
                                    size_t stride, sv_plugin_store_key_t key);
