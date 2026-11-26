#include "sv_ctl1_session.h"

#include <stdio.h>

/* Escape build metadata; never interpolate an untrusted string into wire JSON. */
bool sv_ctl1_ascii_string(const char *s, char out[131])
{
    if(!s || !*s) return false;
    size_t n = 0, size = 0;
    out[n++] = '"';
    while(*s) {
        unsigned char ch = (unsigned char)*s++;
        if(++size > 64 || ch < 32 || ch > 126) return false;
        if(ch == '"' || ch == '\\') out[n++] = '\\';
        out[n++] = (char)ch;
    }
    out[n++] = '"';
    out[n] = 0;
    return true;
}

const char *sv_ctl1_list(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    unsigned count = sv_ctl1_json_count(args);
    uint32_t cursor = 0;
    if(count && (count != 1 || !sv_ctl1_json_uint(sv_ctl1_json_member(args, "cursor"), &cursor)))
        return "invalid_argument";
    if(cursor > device->method_count) return "invalid_argument";
    int start = snprintf(out, size, "{\"items\":[");
    if(start < 0 || (size_t)start >= size) return "too_large";
    size_t used = (size_t)start;
    unsigned i = cursor;
    for(; i < device->method_count && i - cursor < 8; ++i) {
        int n = snprintf(out + used, size - used, "%s{\"target\":\"%s\",\"method\":\"%s\"}",
                         i == cursor ? "" : ",", device->methods[i].target, device->methods[i].name);
        if(n < 0 || (size_t)n >= size - used) return "too_large";
        used += (size_t)n;
    }
    int n = i == device->method_count ? snprintf(out + used, size - used, "]}") :
                                snprintf(out + used, size - used, "],\"next_cursor\":%u}", i);
    return n >= 0 && (size_t)n < size - used ? NULL : "too_large";
}

const char *sv_ctl1_hello(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    char version[131], board[131];
    if(!sv_ctl1_ascii_string(device->firmware, version) || !sv_ctl1_ascii_string(device->board, board))
        return "unavailable";
    int n = snprintf(out, size, "{\"mode\":\"%s\",\"board\":%s,\"fw\":%s,"
                     "\"max_line\":1024,\"max_reads\":1,\"max_actions\":1}", device->mode, board, version);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}

const char *sv_ctl1_firmware(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    char version[131], idf[131];
    if(!device->elf_sha256 || !sv_ctl1_ascii_string(device->firmware, version) ||
       !sv_ctl1_ascii_string(device->idf, idf)) return "unavailable";
    static const char hex[] = "0123456789abcdef";
    char digest[65];
    for(unsigned i = 0; i < 32; ++i) {
        digest[2*i] = hex[device->elf_sha256[i] >> 4];
        digest[2*i+1] = hex[device->elf_sha256[i] & 15];
    }
    digest[64] = 0;
    int n = snprintf(out, size, "{\"version\":%s,\"idf\":%s,\"sha256\":\"%s\"}", version, idf, digest);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}
