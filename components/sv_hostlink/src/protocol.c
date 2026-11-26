#include "slashvibe_hostlink_protocol.h"

uint16_t slashvibe_hostlink_read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

uint32_t slashvibe_hostlink_read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

uint64_t slashvibe_hostlink_read_le64(const uint8_t *p)
{
    uint64_t value = 0;
    for(int i = 7; i >= 0; --i) {
        value = (value << 8) | p[i];
    }
    return value;
}

void slashvibe_hostlink_write_le16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

void slashvibe_hostlink_write_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

void slashvibe_hostlink_write_le64(uint8_t *p, uint64_t value)
{
    for(size_t i = 0; i < 8; ++i) {
        p[i] = (uint8_t)(value >> (i * 8U));
    }
}

uint32_t slashvibe_hostlink_crc32_reflected(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFF;
    for(size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for(int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFU;
}
