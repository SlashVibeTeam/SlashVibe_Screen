#pragma once

#include "large_dashboard.h"

#ifdef __cplusplus
extern "C" {
#endif

large_dashboard_page_t sv_dashboard_page_normalize(large_dashboard_page_t page);
large_dashboard_page_t sv_dashboard_page_next(large_dashboard_page_t page);
large_dashboard_page_t sv_dashboard_page_prev(large_dashboard_page_t page);
const char *sv_dashboard_page_name(large_dashboard_page_t page);

#ifdef __cplusplus
}
#endif
