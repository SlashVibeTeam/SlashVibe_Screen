#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

typedef struct {
    uint16_t period_ms;
    uint16_t row_phase_step_ms;
    lv_opa_t min_halo_opa;
    lv_opa_t max_halo_opa;
    lv_opa_t reduced_motion_opa;
    bool synchronize_rows;
} sv_dashboard_lvgl_status_breathing_profile_t;

typedef struct {
    uint16_t period_ms;
    lv_opa_t min_outer_glow_opa;
    lv_opa_t max_outer_glow_opa;
    lv_opa_t min_highlight_opa;
    lv_opa_t max_highlight_opa;
    lv_opa_t reduced_motion_outer_glow_opa;
    lv_opa_t reduced_motion_highlight_opa;
} sv_dashboard_lvgl_selection_glow_profile_t;
