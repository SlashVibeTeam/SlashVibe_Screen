#include "sv_ctl1_json.h"

#include <string.h>

typedef struct {
    const char *read;
    char *output;
    size_t used;
} parser_t;

static bool put(parser_t *p, char ch)
{
    if(p->used == SV_CTL1_JSON_MAX) return false;
    p->output[p->used++] = ch;
    return true;
}

static void spaces(parser_t *p)
{
    while(*p->read == ' ' || *p->read == '\t' || *p->read == '\r' || *p->read == '\n') ++p->read;
}

static bool hex4(parser_t *p, unsigned *out)
{
    unsigned value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        char ch = *p->read;
        unsigned digit;
        if(ch >= '0' && ch <= '9') digit = ch - '0';
        else if(ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10;
        else if(ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10;
        else return false;
        ++p->read;
        value = value * 16 + digit;
    }
    *out = value;
    return true;
}

static bool escaped_unit(parser_t *p, unsigned unit)
{
    static const char digits[] = "0123456789abcdef";
    return put(p, '\\') && put(p, 'u') && put(p, digits[(unit >> 12) & 15]) &&
           put(p, digits[(unit >> 8) & 15]) && put(p, digits[(unit >> 4) & 15]) &&
           put(p, digits[unit & 15]);
}

static bool put_utf8(parser_t *p, unsigned scalar)
{
    if(scalar <= 0x7ff) {
        return put(p, (char)(0xc0 | (scalar >> 6))) &&
               put(p, (char)(0x80 | (scalar & 63)));
    }
    if(scalar > 0xffff) {
        if(!put(p, (char)(0xf0 | (scalar >> 18))) ||
           !put(p, (char)(0x80 | ((scalar >> 12) & 63)))) return false;
    } else if(!put(p, (char)(0xe0 | (scalar >> 12)))) return false;
    return put(p, (char)(0x80 | ((scalar >> 6) & 63))) &&
           put(p, (char)(0x80 | (scalar & 63)));
}

static bool read_utf8_tail(parser_t *p, unsigned first, unsigned *scalar)
{
    if(first < 0xc2 || first > 0xf4) return false;
    unsigned tail = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    unsigned value = first & (0x7fU >> (tail + 1));
    for(unsigned i = 0; i < tail; ++i) {
        unsigned next = (unsigned char)*p->read;
        if((next & 0xc0) != 0x80) return false;
        ++p->read;
        value = (value << 6) | (next & 63);
    }
    if((tail == 2 && value < 0x800) || (tail == 3 && value < 0x10000) ||
       (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff) return false;
    *scalar = value;
    return true;
}

static bool string(parser_t *p)
{
    static const char escapes[] = "bfnrt";
    static const char controls[] = "\b\f\n\r\t";
    if(*p->read != '"' || !put(p, *p->read++)) return false;
    unsigned scalars = 0;
    while(*p->read != '"') {
        unsigned unit = (unsigned char)*p->read;
        if(unit < 0x20 || ++scalars > SV_CTL1_JSON_STRING_MAX) return false;
        ++p->read;
        if(unit == '\\') {
            char escape = *p->read;
            if(!escape) return false;
            ++p->read;
            if(escape == 'u') {
                if(!hex4(p, &unit)) return false;
            } else if(escape == '"' || escape == '/' || escape == '\\') {
                unit = (unsigned char)escape;
            } else {
                const char *pos = strchr(escapes, escape);
                if(!pos) return false;
                unit = (unsigned char)controls[pos - escapes];
            }
        } else if(unit >= 0x80 && !read_utf8_tail(p, unit, &unit)) return false;
        if(unit >= 0xd800 && unit <= 0xdbff) {
            unsigned low;
            if(strncmp(p->read, "\\u", 2) != 0) return false;
            p->read += 2;
            if(!hex4(p, &low) || low < 0xdc00 || low > 0xdfff ||
               !put_utf8(p, 0x10000 + ((unit - 0xd800) << 10) + low - 0xdc00)) return false;
        } else if(unit >= 0xdc00 && unit <= 0xdfff) {
            return false;
        } else if(unit >= 0x80) {
            if(!put_utf8(p, unit)) return false;
        } else if(unit >= 0x20) {
            if((unit == '"' || unit == '\\') && !put(p, '\\')) return false;
            if(!put(p, (char)unit)) return false;
        } else {
            const char *pos = unit < 32 && unit != 0 ? strchr(controls, (int)unit) : NULL;
            if(pos) {
                if(!put(p, '\\') || !put(p, escapes[pos - controls])) return false;
            } else if(!escaped_unit(p, unit)) return false;
        }
    }
    ++p->read;
    return put(p, '"');
}

/* Walk a value in an already validated, compact span, including nested values. */
static const char *after_value(const char *s, const char *end)
{
    unsigned depth = 0;
    bool quoted = false;
    while(s < end) {
        char ch = *s;
        if(quoted) {
            if(ch == '\\') ++s;
            else if(ch == '"') quoted = false;
        } else if(ch == '"') quoted = true;
        else if(ch == '{' || ch == '[') ++depth;
        else if(ch == '}' || ch == ']') {
            if(!depth) break;
            --depth;
        } else if(!depth && (ch == ',' || ch == ':')) break;
        ++s;
    }
    return s;
}

static void reverse(char *first, char *end)
{
    while(first < end) {
        char tmp = *first;
        *first++ = *--end;
        *end = tmp;
    }
}

static bool value(parser_t *p, unsigned depth);

static bool collection(parser_t *p, unsigned depth, bool object)
{
    char end = object ? '}' : ']';
    if(depth > 5 || !put(p, *p->read++)) return false;
    size_t first = p->used;
    spaces(p);
    if(*p->read != end) {
        unsigned count = 0;
        for(;;) {
            size_t member = p->used;
            size_t insert = member;
            if(object) {
                if(!string(p)) return false;
                /* Prior members end in commas during construction. Insert in
                 * order so replay identity is exact without a hash or heap. */
                size_t key_len = p->used - member;
                for(size_t pos = first; pos < member;) {
                    char *old = p->output + pos;
                    const char *colon = after_value(old, p->output + member);
                    size_t old_len = (size_t)(colon - old);
                    size_t n = old_len < key_len ? old_len : key_len;
                    int order = memcmp(p->output + member, old, n);
                    if(order == 0 && key_len == old_len) return false;
                    if(order < 0 || (order == 0 && key_len < old_len)) { insert = pos; break; }
                    pos = (size_t)(after_value(colon + 1, p->output + member) - p->output) + 1;
                }
                spaces(p);
                if(*p->read++ != ':' || !put(p, ':')) return false;
                spaces(p);
            } else if(++count > 8) return false;
            if(!value(p, depth + 1) || !put(p, ',')) return false;
            if(insert != member) {
                reverse(p->output + insert, p->output + member);
                reverse(p->output + member, p->output + p->used);
                reverse(p->output + insert, p->output + p->used);
            }
            spaces(p);
            if(*p->read == end) break;
            if(*p->read++ != ',') return false;
            spaces(p);
        }
        --p->used;
    }
    ++p->read;
    return put(p, end);
}

static bool value(parser_t *p, unsigned depth)
{
    char ch = *p->read;
    if(ch == '{' || ch == '[') return collection(p, depth, ch == '{');
    if(ch == '"') return string(p);
    if(ch >= '0' && ch <= '9') {
        if(ch == '0') return put(p, *p->read++);
        do {
            if(!put(p, *p->read++)) return false;
        } while(*p->read >= '0' && *p->read <= '9');
        return true;
    }
    const char *literal = ch == 't' ? "true" : "false";
    while(*literal) {
        if(*p->read++ != *literal || !put(p, *literal++)) return false;
    }
    return true;
}

bool sv_ctl1_json_normalize(const char *input, char output[SV_CTL1_JSON_MAX + 1])
{
    parser_t parser = {.read = input, .output = output};
    spaces(&parser);
    if(*parser.read != '{' || !value(&parser, 1)) return false;
    spaces(&parser);
    output[parser.used] = 0;
    return *parser.read == 0;
}

static sv_ctl1_value_t member(sv_ctl1_value_t obj, const char *key, unsigned *count)
{
    if(obj.size < 2 || *obj.text != '{') return (sv_ctl1_value_t){0};
    const char *end = obj.text + obj.size - 1;
    size_t len = key ? strlen(key) : 0;
    for(const char *p = obj.text + 1; p < end;) {
        const char *colon = after_value(p, end);
        const char *next = after_value(colon + 1, end);
        if(count) ++*count;
        if(key && (size_t)(colon - p) == len + 2 && memcmp(p + 1, key, len) == 0)
            return (sv_ctl1_value_t){colon + 1, (size_t)(next - colon - 1)};
        if(next == end) break;
        p = next + 1;
    }
    return (sv_ctl1_value_t){0};
}

sv_ctl1_value_t sv_ctl1_json_member(sv_ctl1_value_t object, const char *key)
{
    return member(object, key, NULL);
}

unsigned sv_ctl1_json_count(sv_ctl1_value_t object)
{
    unsigned count = 0;
    member(object, NULL, &count);
    return count;
}

bool sv_ctl1_json_bool(sv_ctl1_value_t value, bool *out)
{
    if (value.size == 4 && !memcmp(value.text, "true", 4)) {
        *out = true;
    } else if (value.size == 5 && !memcmp(value.text, "false", 5)) {
        *out = false;
    } else {
        return false;
    }
    return true;
}

bool sv_ctl1_json_uint(sv_ctl1_value_t value, uint32_t *out)
{
    if(!value.size) return false;
    uint32_t number = 0;
    for(size_t i = 0; i < value.size; ++i) {
        unsigned digit = (unsigned)(value.text[i] - '0');
        if(digit > 9 || number > (UINT32_MAX - digit) / 10) return false;
        number = number * 10 + digit;
    }
    *out = number;
    return true;
}
