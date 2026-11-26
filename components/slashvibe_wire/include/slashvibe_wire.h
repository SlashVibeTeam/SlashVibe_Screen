#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Raw COBS excludes the transport's trailing zero delimiter. */
uint32_t slashvibe_wire_crc32c(const uint8_t *bytes, size_t length);
bool slashvibe_wire_cobs_encode(const uint8_t *input, size_t input_length,
    uint8_t *output, size_t output_capacity, size_t *output_length);
bool slashvibe_wire_cobs_decode(const uint8_t *input, size_t input_length,
    uint8_t *output, size_t output_capacity, size_t *output_length);

#ifdef __cplusplus
}
#endif
