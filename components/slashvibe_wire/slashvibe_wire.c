#include "slashvibe_wire.h"

uint32_t slashvibe_wire_crc32c(const uint8_t *bytes, size_t length)
{
    if (bytes == NULL && length != 0u) return 0u;
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    for (size_t index = 0u; index < length; ++index) {
        crc ^= bytes[index];
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1) ^
                  (UINT32_C(0x82F63B78) & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

bool slashvibe_wire_cobs_encode(const uint8_t *input,
                        size_t input_length,
                        uint8_t *output,
                        size_t output_capacity,
                        size_t *output_length)
{
    if (input == NULL || output == NULL || output_length == NULL ||
        output_capacity == 0u) return false;

    size_t read_index = 0u;
    size_t write_index = 1u;
    size_t code_index = 0u;
    uint8_t code = 1u;
    while (read_index < input_length) {
        if (input[read_index] == 0u) {
            if (code_index >= output_capacity || write_index >= output_capacity) {
                return false;
            }
            output[code_index] = code;
            code_index = write_index++;
            code = 1u;
            read_index++;
            continue;
        }
        if (write_index >= output_capacity) return false;
        output[write_index++] = input[read_index++];
        code++;
        if (code == UINT8_MAX) {
            if (code_index >= output_capacity || write_index >= output_capacity) {
                return false;
            }
            output[code_index] = code;
            code_index = write_index++;
            code = 1u;
        }
    }
    if (code_index >= output_capacity) return false;
    output[code_index] = code;
    *output_length = write_index;
    return true;
}

bool slashvibe_wire_cobs_decode(const uint8_t *input,
                        size_t input_length,
                        uint8_t *output,
                        size_t output_capacity,
                        size_t *output_length)
{
    if (input == NULL || input_length == 0u || output == NULL ||
        output_length == NULL) return false;

    size_t read_index = 0u;
    size_t write_index = 0u;
    while (read_index < input_length) {
        const uint8_t code = input[read_index++];
        if (code == 0u) return false;
        for (uint16_t count = 1u; count < code; ++count) {
            if (read_index >= input_length || write_index >= output_capacity) {
                return false;
            }
            output[write_index++] = input[read_index++];
        }
        if (code != UINT8_MAX && read_index < input_length) {
            if (write_index >= output_capacity) return false;
            output[write_index++] = 0u;
        }
    }
    *output_length = write_index;
    return true;
}
