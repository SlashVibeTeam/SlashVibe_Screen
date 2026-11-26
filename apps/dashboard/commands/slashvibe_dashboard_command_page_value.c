#include "slashvibe_dashboard_command_page_value.h"

#include <stddef.h>

#include "slashvibe_command_parse.h"

bool slashvibe_dashboard_command_parse_page_value(const char *value,
                                                  large_dashboard_page_t *out_page)
{
    if(out_page == NULL) {
        return false;
    }

    if(slashvibe_command_token_equals(value, "LIST") ||
       slashvibe_command_token_equals(value, "OVERVIEW")) {
        *out_page = LARGE_DASHBOARD_PAGE_LIST;
        return true;
    }

    if(slashvibe_command_token_equals(value, "DETAIL")) {
        *out_page = LARGE_DASHBOARD_PAGE_DETAIL;
        return true;
    }

    if(slashvibe_command_token_equals(value, "TOKEN") ||
       slashvibe_command_token_equals(value, "TOKENS")) {
        *out_page = LARGE_DASHBOARD_PAGE_TOKEN;
        return true;
    }

    if(slashvibe_command_token_equals(value, "DIAGNOSTICS") ||
       slashvibe_command_token_equals(value, "DIAGNOSTIC") ||
       slashvibe_command_token_equals(value, "DEBUG")) {
        *out_page = LARGE_DASHBOARD_PAGE_DIAGNOSTICS;
        return true;
    }

    return false;
}
