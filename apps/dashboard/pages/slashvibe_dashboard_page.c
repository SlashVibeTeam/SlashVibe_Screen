#include "slashvibe_dashboard_page.h"

large_dashboard_page_t sv_dashboard_page_normalize(large_dashboard_page_t page)
{
    if(page == LARGE_DASHBOARD_PAGE_DETAIL || page == LARGE_DASHBOARD_PAGE_TOKEN ||
       page == LARGE_DASHBOARD_PAGE_DIAGNOSTICS) {
        return page;
    }
    return LARGE_DASHBOARD_PAGE_LIST;
}

large_dashboard_page_t sv_dashboard_page_next(large_dashboard_page_t page)
{
    page = sv_dashboard_page_normalize(page);
    return page;
}

large_dashboard_page_t sv_dashboard_page_prev(large_dashboard_page_t page)
{
    page = sv_dashboard_page_normalize(page);
    return page;
}

const char *sv_dashboard_page_name(large_dashboard_page_t page)
{
    switch(sv_dashboard_page_normalize(page)) {
    case LARGE_DASHBOARD_PAGE_LIST:
        return "LIST";
    case LARGE_DASHBOARD_PAGE_DETAIL:
        return "DETAIL";
    case LARGE_DASHBOARD_PAGE_TOKEN:
        return "TOKEN";
    case LARGE_DASHBOARD_PAGE_DIAGNOSTICS:
        return "DIAGNOSTICS";
    case LARGE_DASHBOARD_PAGE_COUNT:
    default:
        return "UNKNOWN";
    }
}
