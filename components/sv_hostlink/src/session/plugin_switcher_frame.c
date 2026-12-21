#include "plugin_switcher_frame.h"

#include "slashvibe_hostlink_protocol.h"
#include "slashvibe_utf8.h"

#include <string.h>

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void write_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

bool slashvibe_plugin_catalog_parse(const uint8_t *frame, size_t size,
                                    slashvibe_hostlink_plugin_catalog_t *out)
{
    if(frame == NULL || out == NULL || size < SLASHVIBE_PLUGIN_CATALOG_HEADER_SIZE ||
       frame[0] != SLASHVIBE_HOSTLINK_OPCODE_PLUGIN_CATALOG ||
       frame[1] != SLASHVIBE_PLUGIN_SWITCHER_VERSION || frame[13] != 0U) {
        return false;
    }
    slashvibe_hostlink_plugin_catalog_t catalog;
    memset(&catalog, 0, sizeof(catalog));
    catalog.revision = read_le32(frame + 2);
    catalog.shown_id = read_le32(frame + 6);
    catalog.clock_minutes = read_le16(frame + 10);
    catalog.count = frame[12];
    if(catalog.revision == 0U || catalog.count > SLASHVIBE_HOSTLINK_PLUGIN_MAX ||
       (catalog.clock_minutes >= 24U * 60U &&
        catalog.clock_minutes != SLASHVIBE_HOSTLINK_PLUGIN_CLOCK_UNKNOWN)) {
        return false;
    }
    size_t offset = SLASHVIBE_PLUGIN_CATALOG_HEADER_SIZE;
    bool shown_listed = catalog.shown_id == 0U;
    for(uint8_t i = 0U; i < catalog.count; ++i) {
        if(size - offset < 6U) return false;
        slashvibe_hostlink_plugin_t *plugin = &catalog.plugins[i];
        plugin->id = read_le32(frame + offset);
        plugin->flags = frame[offset + 4U];
        const size_t length = frame[offset + 5U];
        offset += 6U;
        if(plugin->id == 0U ||
           (plugin->flags & (uint8_t)~SLASHVIBE_HOSTLINK_PLUGIN_FLAG_CANNOT_START) != 0U ||
           length == 0U || length > SLASHVIBE_HOSTLINK_PLUGIN_NAME_MAX ||
           size - offset < length || !sv_utf8_has_text(frame + offset, length)) {
            return false;
        }
        for(uint8_t j = 0U; j < i; ++j) {
            if(catalog.plugins[j].id == plugin->id) return false;
        }
        memcpy(plugin->name, frame + offset, length);
        plugin->name[length] = '\0';
        offset += length;
        shown_listed = shown_listed || plugin->id == catalog.shown_id;
    }
    if(offset != size || !shown_listed) return false;
    *out = catalog;
    return true;
}

bool slashvibe_plugin_thumbnail_id(const uint8_t *frame, size_t size, uint32_t *out_id)
{
    if(frame == NULL || out_id == NULL || size < 6U) return false;
    *out_id = read_le32(frame + 2);
    return true;
}

slashvibe_plugin_thumbnail_result_t slashvibe_plugin_thumbnail_accept(
    slashvibe_plugin_thumbnail_assembly_t *assembly,
    const uint8_t *frame, size_t size, uint8_t *image)
{
    if(assembly == NULL) return SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED;
    const bool well_formed = frame != NULL && image != NULL &&
        size == SLASHVIBE_PLUGIN_THUMBNAIL_HEADER_SIZE +
                SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES &&
        frame[0] == SLASHVIBE_HOSTLINK_OPCODE_PLUGIN_THUMBNAIL &&
        frame[1] == SLASHVIBE_PLUGIN_SWITCHER_VERSION &&
        read_le16(frame + 12) == SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS;
    const uint32_t id = well_formed ? read_le32(frame + 2) : 0U;
    const uint32_t serial = well_formed ? read_le32(frame + 6) : 0U;
    const uint16_t index = well_formed ? read_le16(frame + 10) : UINT16_MAX;
    if(!well_formed || id == 0U || serial == 0U ||
       index >= SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS) {
        assembly->active = false;
        return SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED;
    }
    if(index == 0U) {
        *assembly = (slashvibe_plugin_thumbnail_assembly_t){
            .active = true, .id = id, .serial = serial, .next_index = 0U,
        };
    } else if(!assembly->active || assembly->id != id || assembly->serial != serial ||
              assembly->next_index != index) {
        assembly->active = false;
        return SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED;
    }
    memcpy(image + (size_t)index * SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES,
           frame + SLASHVIBE_PLUGIN_THUMBNAIL_HEADER_SIZE,
           SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES);
    assembly->next_index = (uint16_t)(index + 1U);
    if(assembly->next_index < SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS) {
        return SLASHVIBE_PLUGIN_THUMBNAIL_PARTIAL;
    }
    assembly->active = false;
    return SLASHVIBE_PLUGIN_THUMBNAIL_COMPLETE;
}

void slashvibe_plugin_switcher_event_encode(uint8_t out[SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE],
                                            uint8_t event, uint32_t catalog_revision,
                                            uint32_t id)
{
    out[0] = SLASHVIBE_HOSTLINK_OPCODE_PLUGIN_SWITCHER_EVENT;
    out[1] = SLASHVIBE_PLUGIN_SWITCHER_VERSION;
    out[2] = event;
    write_le32(out + 3, catalog_revision);
    write_le32(out + 7, id);
}
