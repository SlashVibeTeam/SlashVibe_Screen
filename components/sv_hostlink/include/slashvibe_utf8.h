#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* True for valid UTF-8 with at least one non-whitespace scalar. */
bool sv_utf8_has_text(const uint8_t *source, size_t size);

size_t sv_utf8_copy(char *destination,
                    size_t destination_size,
                    const uint8_t *source,
                    size_t source_size);

#ifdef __cplusplus
}
#endif
