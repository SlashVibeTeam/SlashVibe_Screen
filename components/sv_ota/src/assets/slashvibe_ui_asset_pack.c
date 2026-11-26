#include "slashvibe_ui_asset_pack.h"

#include <string.h>

enum { HEADER_SIZE = 32, MANIFEST_MAX = 4096, MANIFEST_LINE_MAX = 256 };

typedef struct {
    char name[SV_UI_ASSET_PACK_MAX_NAME];
    size_t offset;
    size_t span;
} pack_entry_t;

static const char *const required_names[SV_UI_ASSET_PACK_REQUIRED_COUNT] = {
    "cjk16.bin", "cjk24.bin", "cjk26.bin", "cjk32.bin", "manifest.txt",
};

static uint32_t read_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static uint16_t read_u16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static sv_ui_asset_pack_result_t read_bytes(
    const sv_ui_asset_pack_reader_t *reader, size_t offset, void *buffer, size_t size)
{
    if(offset > reader->image_size || size > reader->image_size - offset)
        return SV_UI_ASSET_PACK_OUT_OF_BOUNDS;
    uint8_t *destination = buffer;
    while(size > 0U) {
        size_t count = size < SV_UI_ASSET_PACK_READ_MAX ? size : SV_UI_ASSET_PACK_READ_MAX;
        if(!reader->read(reader->context, offset, destination, count))
            return SV_UI_ASSET_PACK_READ_FAILED;
        offset += count;
        destination += count;
        size -= count;
    }
    return SV_UI_ASSET_PACK_OK;
}

static sv_ui_asset_pack_result_t validate_font(
    const sv_ui_asset_pack_reader_t *reader, const sv_ui_asset_pack_file_t *file,
    uint16_t font_size)
{
    uint8_t head[48];
    if(file->size < sizeof(head)) return SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER;
    sv_ui_asset_pack_result_t result = read_bytes(reader, file->offset, head, sizeof(head));
    if(result != SV_UI_ASSET_PACK_OK) return result;
    const uint16_t tables = read_u16(head + 12);
    if(read_u32(head) != sizeof(head) || memcmp(head + 4, "head", 4) != 0 ||
       read_u32(head + 8) != 1U || read_u16(head + 14) != font_size ||
       (tables != 3U && tables != 4U))
        return SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER;

    static const char *const labels[] = {"cmap", "loca", "glyf", "kern"};
    size_t offset = sizeof(head);
    for(unsigned index = 0U; index < tables; ++index) {
        uint8_t table[8];
        if(offset > file->size || sizeof(table) > file->size - offset)
            return SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER;
        result = read_bytes(reader, file->offset + offset, table, sizeof(table));
        if(result != SV_UI_ASSET_PACK_OK) return result;
        size_t length = read_u32(table);
        if(memcmp(table + 4, labels[index], 4) != 0 || length < sizeof(table) ||
           length > file->size - offset)
            return SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER;
        offset += length;
    }
    return offset == file->size ? SV_UI_ASSET_PACK_OK : SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER;
}

static bool manifest_line_compatible(const char *line, unsigned line_number,
                                    bool *sizes_seen, char pack_version[16])
{
    if(line_number == 0U) return strcmp(line, "SVUI1") == 0;
    if(line_number == 1U) return strcmp(line, "schema=1") == 0;
    if(strncmp(line, "schema=", 7) == 0 || strcmp(line, "SVUI1") == 0) return false;
    if(strncmp(line, "pack_version=", 13) == 0) {
        size_t length = strlen(line + 13);
        if(pack_version[0] != '\0' || length == 0U || length > 15U) return false;
        for(size_t i = 0; i < length; ++i)
            if((unsigned char)line[13 + i] < 0x21U || (unsigned char)line[13 + i] > 0x7eU) return false;
        memcpy(pack_version, line + 13, length + 1U);
    }
    if(strncmp(line, "sizes=", 6) == 0) {
        if(*sizes_seen || strcmp(line, "sizes=16,24,26,32") != 0) return false;
        *sizes_seen = true;
    }
    return true;
}

static sv_ui_asset_pack_result_t validate_manifest(
    const sv_ui_asset_pack_reader_t *reader, const sv_ui_asset_pack_file_t *file,
    char pack_version[16])
{
    if(file->size < sizeof("SVUI1\nschema=1\n") - 1U || file->size > MANIFEST_MAX)
        return SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST;
    uint8_t block[SV_UI_ASSET_PACK_READ_MAX];
    char line[MANIFEST_LINE_MAX];
    size_t used = 0U;
    unsigned line_number = 0U;
    bool sizes_seen = false;
    for(size_t offset = 0U; offset < file->size;) {
        size_t count = file->size - offset;
        if(count > sizeof(block)) count = sizeof(block);
        sv_ui_asset_pack_result_t result = read_bytes(reader, file->offset + offset, block, count);
        if(result != SV_UI_ASSET_PACK_OK) return result;
        for(size_t index = 0U; index < count; ++index) {
            uint8_t byte = block[index];
            if(byte == '\n') {
                line[used] = '\0';
                if(!manifest_line_compatible(line, line_number++, &sizes_seen, pack_version))
                    return SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST;
                used = 0U;
            } else {
                if(byte < 0x20U || byte > 0x7eU || used == sizeof(line) - 1U)
                    return SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST;
                line[used++] = (char)byte;
            }
        }
        offset += count;
    }
    if(used > 0U) {
        line[used] = '\0';
        if(!manifest_line_compatible(line, line_number++, &sizes_seen, pack_version))
            return SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST;
    }
    return line_number >= 2U ? SV_UI_ASSET_PACK_OK : SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST;
}

sv_ui_asset_pack_result_t sv_ui_asset_pack_validate(
    const sv_ui_asset_pack_reader_t *reader, bool verify_checksum,
    sv_ui_asset_pack_info_t *info)
{
    if(info != NULL) memset(info, 0, sizeof(*info));
    if(reader == NULL || reader->read == NULL) return SV_UI_ASSET_PACK_INVALID_ARGUMENT;
    if(reader->image_size < HEADER_SIZE) return SV_UI_ASSET_PACK_INVALID_HEADER;
    if(reader->image_size > SV_UI_ASSET_PACK_MAX_IMAGE_SIZE)
        return SV_UI_ASSET_PACK_LIMIT_EXCEEDED;
    uint8_t header[HEADER_SIZE];
    sv_ui_asset_pack_result_t result = read_bytes(reader, 0U, header, sizeof(header));
    if(result != SV_UI_ASSET_PACK_OK) return result;
    if(memcmp(header, "MMAP", 4) != 0 || read_u32(header + 24) != 0U ||
       read_u32(header + 28) != 0U || read_u32(header + 16) > UINT16_MAX)
        return SV_UI_ASSET_PACK_INVALID_HEADER;
    if(read_u32(header + 4) != 0x00010000U) return SV_UI_ASSET_PACK_UNSUPPORTED_VERSION;
    size_t name_size = read_u32(header + 8);
    uint32_t files = read_u32(header + 12);
    if(name_size == 0U || name_size > SV_UI_ASSET_PACK_MAX_NAME ||
       (name_size & 3U) != 0U || files == 0U || files > SV_UI_ASSET_PACK_MAX_FILES)
        return SV_UI_ASSET_PACK_LIMIT_EXCEEDED;
    size_t payload_size = read_u32(header + 20);
    if(payload_size != reader->image_size - HEADER_SIZE)
        return SV_UI_ASSET_PACK_OUT_OF_BOUNDS;
    size_t stride = name_size + 12U;
    /* Perform division before multiplication to avoid integer overflows when * stride is used for file handling. */
    if(files > payload_size / stride) return SV_UI_ASSET_PACK_OUT_OF_BOUNDS;
    size_t table_size = files * stride;
    size_t data_size = payload_size - table_size;
    size_t data_start = HEADER_SIZE + table_size;
    pack_entry_t entries[SV_UI_ASSET_PACK_MAX_FILES];
    sv_ui_asset_pack_info_t validated = {
        .image_size = reader->image_size,
        .payload_size = payload_size,
        .file_count = files,
        .checksum = (uint16_t)read_u32(header + 16),
        .schema = 1U,
    };
    for(uint32_t index = 0U; index < files; ++index) {
        uint8_t entry[SV_UI_ASSET_PACK_MAX_NAME + 12];
        result = read_bytes(reader, HEADER_SIZE + index * stride, entry, stride);
        if(result != SV_UI_ASSET_PACK_OK) return result;
        const uint8_t *terminator = memchr(entry, 0, name_size);
        if(terminator == NULL || terminator == entry) return SV_UI_ASSET_PACK_INVALID_NAME;
        size_t length = (size_t)(terminator - entry);
        for(size_t character = 0U; character < length; ++character) {
            if(entry[character] < 0x21U || entry[character] > 0x7eU ||
               entry[character] == '/' || entry[character] == '\\')
                return SV_UI_ASSET_PACK_INVALID_NAME;
        }
        for(size_t padding = length; padding < name_size; ++padding)
            if(entry[padding] != 0U) return SV_UI_ASSET_PACK_INVALID_NAME;
        memcpy(entries[index].name, entry, length + 1U);
        size_t file_size = read_u32(entry + name_size);
        size_t offset = read_u32(entry + name_size + 4U);
        if(offset > data_size || data_size - offset < 2U ||
           file_size > data_size - offset - 2U)
            return SV_UI_ASSET_PACK_OUT_OF_BOUNDS;
        entries[index].offset = offset;
        entries[index].span = file_size + 2U;
        for(uint32_t previous = 0U; previous < index; ++previous) {
            if(strcmp(entries[previous].name, entries[index].name) == 0)
                return SV_UI_ASSET_PACK_DUPLICATE_NAME;
            if(offset < entries[previous].offset + entries[previous].span &&
               entries[previous].offset < offset + entries[index].span)
                return SV_UI_ASSET_PACK_OVERLAPPING_FILES;
        }
        uint8_t marker[2];
        result = read_bytes(reader, data_start + offset, marker, sizeof(marker));
        if(result != SV_UI_ASSET_PACK_OK) return result;
        if(marker[0] != 0x5aU || marker[1] != 0x5aU)
            return SV_UI_ASSET_PACK_INVALID_FILE_MARKER;
        for(unsigned required = 0U; required < SV_UI_ASSET_PACK_REQUIRED_COUNT; ++required) {
            if(strcmp(entries[index].name, required_names[required]) == 0)
                validated.required[required] = (sv_ui_asset_pack_file_t) {
                    .offset = data_start + offset + 2U,
                    .size = file_size,
                };
        }
    }
    for(unsigned required = 0U; required < SV_UI_ASSET_PACK_REQUIRED_COUNT; ++required)
        if(validated.required[required].size == 0U) return SV_UI_ASSET_PACK_REQUIRED_FILE_MISSING;

    if(verify_checksum) {
        uint8_t block[SV_UI_ASSET_PACK_READ_MAX];
        uint32_t checksum = 0U;
        for(size_t offset = HEADER_SIZE; offset < reader->image_size;) {
            size_t count = reader->image_size - offset;
            if(count > sizeof(block)) count = sizeof(block);
            result = read_bytes(reader, offset, block, count);
            if(result != SV_UI_ASSET_PACK_OK) return result;
            for(size_t index = 0U; index < count; ++index) checksum += block[index];
            offset += count;
        }
        if((checksum & UINT16_MAX) != validated.checksum)
            return SV_UI_ASSET_PACK_CHECKSUM_MISMATCH;
    }
    static const uint16_t sizes[] = {16U, 24U, 26U, 32U};
    for(unsigned font = 0U; font < sizeof(sizes) / sizeof(sizes[0]); ++font) {
        result = validate_font(reader, &validated.required[font], sizes[font]);
        if(result != SV_UI_ASSET_PACK_OK) return result;
    }
    result = validate_manifest(reader, &validated.required[4], validated.pack_version);
    if(result != SV_UI_ASSET_PACK_OK) return result;
    if(info != NULL) *info = validated;
    return SV_UI_ASSET_PACK_OK;
}

const char *sv_ui_asset_pack_result_name(sv_ui_asset_pack_result_t result)
{
    switch(result) {
        case SV_UI_ASSET_PACK_OK: return "ok";
        case SV_UI_ASSET_PACK_INVALID_ARGUMENT: return "invalid_argument";
        case SV_UI_ASSET_PACK_READ_FAILED: return "read_failed";
        case SV_UI_ASSET_PACK_INVALID_HEADER: return "invalid_header";
        case SV_UI_ASSET_PACK_UNSUPPORTED_VERSION: return "unsupported_version";
        case SV_UI_ASSET_PACK_LIMIT_EXCEEDED: return "limit_exceeded";
        case SV_UI_ASSET_PACK_OUT_OF_BOUNDS: return "out_of_bounds";
        case SV_UI_ASSET_PACK_INVALID_NAME: return "invalid_name";
        case SV_UI_ASSET_PACK_DUPLICATE_NAME: return "duplicate_name";
        case SV_UI_ASSET_PACK_OVERLAPPING_FILES: return "overlapping_files";
        case SV_UI_ASSET_PACK_INVALID_FILE_MARKER: return "invalid_file_marker";
        case SV_UI_ASSET_PACK_CHECKSUM_MISMATCH: return "checksum_mismatch";
        case SV_UI_ASSET_PACK_REQUIRED_FILE_MISSING: return "required_file_missing";
        case SV_UI_ASSET_PACK_INCOMPATIBLE_MANIFEST: return "incompatible_manifest";
        case SV_UI_ASSET_PACK_INVALID_FONT_CONTAINER: return "invalid_font_container";
        default: return "unknown";
    }
}
