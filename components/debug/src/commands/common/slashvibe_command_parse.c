#include "slashvibe_command_parse.h"

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>

bool slashvibe_command_token_equals(const char *lhs, const char *rhs)
{
    if(lhs == NULL || rhs == NULL) {
        return false;
    }

    while(*lhs != '\0' && *rhs != '\0') {
        if(toupper((unsigned char)*lhs) != toupper((unsigned char)*rhs)) {
            return false;
        }
        lhs++;
        rhs++;
    }
    return *lhs == '\0' && *rhs == '\0';
}

const char *slashvibe_command_prefixed_value(const char *text, const char *prefix)
{
    if(text == NULL || prefix == NULL) return NULL;

    while(*prefix != '\0') {
        if(*text == '\0') return NULL;
        if(toupper((unsigned char)*text) != toupper((unsigned char)*prefix)) {
            return NULL;
        }
        text++;
        prefix++;
    }
    return text;
}

bool slashvibe_command_parse_bool(const char *text, bool *out)
{
    if(out == NULL) return false;

    if(slashvibe_command_token_equals(text, "1") ||
       slashvibe_command_token_equals(text, "ON") ||
       slashvibe_command_token_equals(text, "TRUE") ||
       slashvibe_command_token_equals(text, "ENABLE") ||
       slashvibe_command_token_equals(text, "ENABLED")) {
        *out = true;
        return true;
    }

    if(slashvibe_command_token_equals(text, "0") ||
       slashvibe_command_token_equals(text, "OFF") ||
       slashvibe_command_token_equals(text, "FALSE") ||
       slashvibe_command_token_equals(text, "DISABLE") ||
       slashvibe_command_token_equals(text, "DISABLED")) {
        *out = false;
        return true;
    }

    return false;
}

bool slashvibe_command_parse_i32(const char *text, int32_t *out)
{
    if(text == NULL || *text == '\0' || out == NULL) {
        return false;
    }

    char *end = NULL;
    long value = strtol(text, &end, 10);
    while(end != NULL && *end == ' ') {
        end++;
    }
    if(end == text || (end != NULL && *end != '\0')) {
        return false;
    }

    *out = (int32_t)value;
    return true;
}

bool slashvibe_command_parse_float(const char *text, float *out)
{
    if(text == NULL || out == NULL) {
        return false;
    }

    char *end = NULL;
    float value = strtof(text, &end);
    if(end == text) {
        return false;
    }
    while(end != NULL && *end == ' ') {
        end++;
    }
    if(end != NULL && *end != '\0') {
        return false;
    }

    *out = value;
    return true;
}

bool slashvibe_command_parse_index(const char *text, int max_count, int *out)
{
    if(text == NULL || out == NULL) {
        return false;
    }

    char *end = NULL;
    long value = strtol(text, &end, 10);
    if(end == text) {
        return false;
    }
    while(end != NULL && *end == ' ') {
        end++;
    }
    if((end != NULL && *end != '\0') || value < 0 || value >= max_count) {
        return false;
    }

    *out = (int)value;
    return true;
}
