/* Plugin switcher: plugin-switcher-v1 frames (0x2C, 0x2D, 0x2E) and the
 * row/overview model. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plugin_switcher_frame.h"
#include "slashvibe_plugin_switcher.h"

static size_t put_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
    return 4U;
}

/* Catalog with plugins 7 "Focus timer" and 9 "Lyrics" (cannot start). */
static size_t catalog_frame(uint8_t *frame, uint32_t revision, uint32_t shown)
{
    size_t n = 0U;
    frame[n++] = 0x2C;
    frame[n++] = 1U;
    n += put_le32(frame + n, revision);
    n += put_le32(frame + n, shown);
    frame[n++] = (uint8_t)(870U & 0xFFU);
    frame[n++] = (uint8_t)(870U >> 8);
    frame[n++] = 2U;
    frame[n++] = 0U;
    n += put_le32(frame + n, 7U);
    frame[n++] = 0U;
    frame[n++] = 11U;
    memcpy(frame + n, "Focus timer", 11U);
    n += 11U;
    n += put_le32(frame + n, 9U);
    frame[n++] = 1U;
    frame[n++] = 6U;
    memcpy(frame + n, "Lyrics", 6U);
    n += 6U;
    return n;
}

static void parses_catalog(void)
{
    uint8_t frame[64];
    const size_t size = catalog_frame(frame, 3U, 7U);
    slashvibe_hostlink_plugin_catalog_t catalog;
    assert(slashvibe_plugin_catalog_parse(frame, size, &catalog));
    assert(catalog.revision == 3U && catalog.shown_id == 7U && catalog.clock_minutes == 870U);
    assert(catalog.count == 2U && catalog.plugins[0].id == 7U);
    assert(strcmp(catalog.plugins[0].name, "Focus timer") == 0);
    assert(catalog.plugins[1].flags == SLASHVIBE_HOSTLINK_PLUGIN_FLAG_CANNOT_START);
    assert(strcmp(catalog.plugins[1].name, "Lyrics") == 0);

    /* An empty catalog is valid and shows only Agent Monitor. */
    const uint8_t empty[] = {0x2C, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0};
    assert(slashvibe_plugin_catalog_parse(empty, sizeof(empty), &catalog));
    assert(catalog.count == 0U && catalog.clock_minutes == SLASHVIBE_HOSTLINK_PLUGIN_CLOCK_UNKNOWN);
}

static void checks_utf8_name_limit(void)
{
    /* Sixteen three-byte glyphs fit. A truncated final glyph is invalid. */
    uint8_t frame[20U + 48U] = {0x2C, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 7, 0, 0, 0, 0, 48};
    for(size_t i = 20U; i < sizeof(frame); i += 3U) {
        memcpy(frame + i, "\xE4\xBC\x9A", 3U);
    }
    slashvibe_hostlink_plugin_catalog_t catalog;
    assert(slashvibe_plugin_catalog_parse(frame, sizeof(frame), &catalog));
    assert(strlen(catalog.plugins[0].name) == 48U);
    assert(memcmp(catalog.plugins[0].name, frame + 20U, 48U) == 0);
    --frame[19];
    assert(!slashvibe_plugin_catalog_parse(frame, sizeof(frame) - 1U, &catalog));
}

static void rejects_bad_catalogs(void)
{
    uint8_t good[64];
    const size_t size = catalog_frame(good, 3U, 7U);
    struct {
        size_t offset;
        uint8_t value;
    } edits[] = {
        {1, 2},      /* version */
        {2, 0},      /* revision 0 (with bytes 3..5 already 0) */
        {6, 8},      /* shown is not listed */
        {12, 3},     /* count beyond the entries */
        {13, 1},     /* reserved */
        {18, 2},     /* reserved flag bit */
        {19, 0},     /* empty name */
        {31, 7},     /* duplicate ID */
        {39, 0xC3},  /* invalid UTF-8 in a name */
    };
    for(size_t i = 0U; i < sizeof(edits) / sizeof(edits[0]); ++i) {
        uint8_t frame[64];
        memcpy(frame, good, size);
        frame[edits[i].offset] = edits[i].value;
        slashvibe_hostlink_plugin_catalog_t catalog = {.revision = 42U};
        assert(!slashvibe_plugin_catalog_parse(frame, size, &catalog));
        assert(catalog.revision == 42U);
    }
    slashvibe_hostlink_plugin_catalog_t catalog;
    assert(!slashvibe_plugin_catalog_parse(good, size - 1U, &catalog));
    uint8_t longer[65];
    memcpy(longer, good, size);
    longer[size] = 0U;
    assert(!slashvibe_plugin_catalog_parse(longer, size + 1U, &catalog));
    uint8_t clock[64];
    memcpy(clock, good, size);
    clock[10] = (uint8_t)(1440U & 0xFFU);
    clock[11] = (uint8_t)(1440U >> 8);
    assert(!slashvibe_plugin_catalog_parse(clock, size, &catalog));
}

static void fragment(uint8_t *frame, uint32_t id, uint32_t serial, uint16_t index)
{
    frame[0] = 0x2D;
    frame[1] = 1U;
    put_le32(frame + 2, id);
    put_le32(frame + 6, serial);
    frame[10] = (uint8_t)index;
    frame[11] = (uint8_t)(index >> 8);
    frame[12] = SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS;
    frame[13] = 0U;
    memset(frame + SLASHVIBE_PLUGIN_THUMBNAIL_HEADER_SIZE, (int)index,
           SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES);
}

static void assembles_thumbnails(void)
{
    enum { SIZE = SLASHVIBE_PLUGIN_THUMBNAIL_HEADER_SIZE + SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENT_BYTES };
    assert(SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS == 49U);
    uint8_t *image = calloc(1U, SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_BYTES);
    uint8_t frame[SIZE];
    slashvibe_plugin_thumbnail_assembly_t assembly = {0};
    for(uint16_t i = 0U; i < SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS; ++i) {
        fragment(frame, 7U, 1U, i);
        const slashvibe_plugin_thumbnail_result_t result =
            slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE, image);
        assert(result == (i + 1U == SLASHVIBE_PLUGIN_THUMBNAIL_FRAGMENTS ?
            SLASHVIBE_PLUGIN_THUMBNAIL_COMPLETE : SLASHVIBE_PLUGIN_THUMBNAIL_PARTIAL));
    }
    assert(image[0] == 0U && image[SLASHVIBE_HOSTLINK_PLUGIN_THUMBNAIL_BYTES - 1U] == 48U);
    assert(!assembly.active);

    /* A gap, another serial or a short fragment abandons the image. */
    fragment(frame, 7U, 2U, 0U);
    assert(slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE, image) ==
           SLASHVIBE_PLUGIN_THUMBNAIL_PARTIAL);
    fragment(frame, 7U, 2U, 2U);
    assert(slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE, image) ==
           SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED);
    fragment(frame, 7U, 2U, 1U);
    assert(slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE, image) ==
           SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED);
    fragment(frame, 7U, 3U, 0U);
    assert(slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE, image) ==
           SLASHVIBE_PLUGIN_THUMBNAIL_PARTIAL);
    fragment(frame, 7U, 4U, 1U);
    assert(slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE, image) ==
           SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED);
    fragment(frame, 7U, 3U, 0U);
    assert(slashvibe_plugin_thumbnail_accept(&assembly, frame, SIZE - 1U, image) ==
           SLASHVIBE_PLUGIN_THUMBNAIL_DROPPED);
    free(image);
}

static void encodes_events(void)
{
    uint8_t event[SLASHVIBE_PLUGIN_SWITCHER_EVENT_SIZE];
    slashvibe_plugin_switcher_event_encode(event, SV_PLUGIN_SWITCHER_EVENT_SELECTED, 3U, 7U);
    const uint8_t expected[] = {0x2E, 1, 3, 3, 0, 0, 0, 7, 0, 0, 0};
    assert(memcmp(event, expected, sizeof(expected)) == 0);
}

static sv_plugin_switcher_t switcher_with(size_t plugins)
{
    sv_plugin_switcher_t switcher;
    memset(&switcher, 0, sizeof(switcher));
    sv_plugin_switcher_init(&switcher);
    sv_plugin_switcher_item_t items[SV_PLUGIN_SWITCHER_PLUGIN_MAX];
    memset(items, 0, sizeof(items));
    for(size_t i = 0U; i < plugins; ++i) {
        items[i].id = 100U + (uint32_t)i;
        snprintf(items[i].name, sizeof(items[i].name), "Plugin %zu", i);
    }
    assert(sv_plugin_switcher_set_plugins(&switcher, items, plugins) || plugins == 0U);
    return switcher;
}

static void row_wraps_from_three_cards(void)
{
    sv_plugin_switcher_t two = switcher_with(1U);
    sv_plugin_switcher_open(&two, 0U);
    assert(sv_plugin_switcher_handle(&two, SV_PLUGIN_SWITCHER_INPUT_LEFT) ==
           SV_PLUGIN_SWITCHER_RESULT_AT_EDGE);
    sv_plugin_switcher_t three = switcher_with(2U);
    sv_plugin_switcher_open(&three, 0U);
    assert(sv_plugin_switcher_handle(&three, SV_PLUGIN_SWITCHER_INPUT_LEFT) ==
           SV_PLUGIN_SWITCHER_RESULT_MOVED);
    assert(three.focus == 2U);
    int32_t slot = 0;
    assert(sv_plugin_switcher_row_slot(&three, 0U, &slot) && slot == 1);

    /* Five or more cards show two on each side. */
    sv_plugin_switcher_t five = switcher_with(4U);
    sv_plugin_switcher_open(&five, 101U);
    assert(five.focus == 2U && five.origin_id == 101U);
    assert(sv_plugin_switcher_row_slot(&five, 0U, &slot) && slot == -2);
    assert(sv_plugin_switcher_row_slot(&five, 4U, &slot) && slot == 2);
    const sv_plugin_switcher_card_geometry_t center = sv_plugin_switcher_card_geometry(&five, 2U, 0U);
    assert(2 * center.x + center.size == SV_PLUGIN_SWITCHER_SCREEN_W - 1);
    assert(center.y == 110 && center.size == 220 && center.opa == 255);
}

static void overview_scrolls_and_stops(void)
{
    sv_plugin_switcher_t switcher = switcher_with(19U);
    sv_plugin_switcher_open(&switcher, 0U);
    assert(sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_KEY4) ==
           SV_PLUGIN_SWITCHER_RESULT_TO_GRID);
    assert(sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_LEFT) ==
           SV_PLUGIN_SWITCHER_RESULT_AT_EDGE);
    assert(sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_UP) ==
           SV_PLUGIN_SWITCHER_RESULT_AT_EDGE);
    for(int i = 0; i < 3; ++i) {
        assert(sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_DOWN) ==
               SV_PLUGIN_SWITCHER_RESULT_MOVED);
    }
    assert(switcher.focus == 15U && switcher.first_row == 1U);
    const sv_plugin_switcher_scrollbar_t bar = sv_plugin_switcher_scrollbar(&switcher);
    assert(bar.visible && bar.thumb_h == 300 && bar.thumb_y == 100);
    /* Down on the last row of 20 cards stops; the focus does not wrap. */
    assert(sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_DOWN) ==
           SV_PLUGIN_SWITCHER_RESULT_AT_EDGE);
    for(int i = 0; i < 4; ++i) (void)sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_RIGHT);
    assert(switcher.focus == 19U);
    assert(sv_plugin_switcher_handle(&switcher, SV_PLUGIN_SWITCHER_INPUT_KEY4) ==
           SV_PLUGIN_SWITCHER_RESULT_CLOSE);
    assert(!sv_plugin_switcher_is_open(&switcher));
    /* It opens again on the row, at the page it came from. */
    sv_plugin_switcher_open(&switcher, 0U);
    assert(switcher.mode == SV_PLUGIN_SWITCHER_ROW && switcher.focus == 0U &&
           switcher.first_row == 0U);
}

static void catalog_change_keeps_focus(void)
{
    sv_plugin_switcher_t switcher = switcher_with(4U);
    sv_plugin_switcher_open(&switcher, 102U);
    sv_plugin_switcher_item_t items[2];
    memset(items, 0, sizeof(items));
    items[0].id = 102U;
    items[1].id = 103U;
    assert(sv_plugin_switcher_set_plugins(&switcher, items, 2U));
    assert(sv_plugin_switcher_focused(&switcher)->id == 102U && switcher.origin_id == 102U);
    items[0].id = 104U;
    assert(sv_plugin_switcher_set_plugins(&switcher, items, 2U));
    assert(switcher.focus == 0U && switcher.origin_id == 0U);
    assert(sv_plugin_switcher_set_plugins(&switcher, NULL, 0U));
    assert(!sv_plugin_switcher_set_plugins(&switcher, NULL, 0U));
    assert(switcher.count == 1U && sv_plugin_switcher_focused(&switcher)->id == 0U);
}

int main(void)
{
    parses_catalog();
    checks_utf8_name_limit();
    rejects_bad_catalogs();
    assembles_thumbnails();
    encodes_events();
    row_wraps_from_three_cards();
    overview_scrolls_and_stops();
    catalog_change_keeps_focus();
    puts("Plugin switcher checks passed");
    return 0;
}
