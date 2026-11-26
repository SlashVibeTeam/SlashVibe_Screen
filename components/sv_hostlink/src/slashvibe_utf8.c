#include "slashvibe_utf8.h"

#include <string.h>

static size_t sequence_length(const uint8_t *text, size_t remaining)
{
    uint8_t first = text[0];
    if(first < 0x80U) return 1U;

    size_t length;
    uint32_t codepoint;
    uint32_t minimum;
    if((first & 0xE0U) == 0xC0U) {
        length = 2U;
        codepoint = first & 0x1FU;
        minimum = 0x80U;
    } else if((first & 0xF0U) == 0xE0U) {
        length = 3U;
        codepoint = first & 0x0FU;
        minimum = 0x800U;
    } else if((first & 0xF8U) == 0xF0U) {
        length = 4U;
        codepoint = first & 0x07U;
        minimum = 0x10000U;
    } else {
        return 0U;
    }
    if(length > remaining) return 0U;

    for(size_t i = 1U; i < length; ++i) {
        uint8_t continuation = text[i];
        if((continuation & 0xC0U) != 0x80U) return 0U;
        codepoint = (codepoint << 6U) | (continuation & 0x3FU);
    }
    if(codepoint < minimum || codepoint > 0x10FFFFU ||
       (codepoint >= 0xD800U && codepoint <= 0xDFFFU)) {
        return 0U;
    }
    return length;
}

bool sv_utf8_has_text(const uint8_t *source, size_t size)
{
    if(!source) return false;
    bool content = false;
    while(size) {
        size_t n = sequence_length(source, size);
        if(!n || !source[0]) return false;
        uint32_t c = n == 1 ? source[0] : source[0] & (0x7fu >> n);
        for(size_t i = 1; i < n; ++i) c = (c << 6) | (source[i] & 63u);
        bool space = (c >= 9 && c <= 13) || c == 0x20 || c == 0x85 || c == 0xa0 ||
            c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 ||
            c == 0x202f || c == 0x205f || c == 0x3000;
        content |= !space;
        source += n;
        size -= n;
    }
    return content;
}

size_t sv_utf8_copy(char *destination,
                    size_t destination_size,
                    const uint8_t *source,
                    size_t source_size)
{
    if(destination == NULL || destination_size == 0U) return 0U;

    size_t copied = 0U;
    if(source != NULL) {
        while(copied < source_size && source[copied] != 0U) {
            size_t length = sequence_length(source + copied, source_size - copied);
            if(length == 0U || copied + length >= destination_size) break;
            memcpy(destination + copied, source + copied, length);
            copied += length;
        }
    }
    destination[copied] = '\0';
    return copied;
}
