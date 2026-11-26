#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SV_DASHBOARD_LOCAL_INPUT_FOCUS_PREV = 0,
    SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT,
    SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL,
    SV_DASHBOARD_LOCAL_INPUT_BACK,
    SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP,
    SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN,
    SV_DASHBOARD_LOCAL_INPUT_ACTIVATE,
    SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT,
} sv_dashboard_local_input_t;

typedef void (*sv_dashboard_local_input_cb_t)(sv_dashboard_local_input_t input,
                                               void *user_data);

#ifdef __cplusplus
}
#endif
