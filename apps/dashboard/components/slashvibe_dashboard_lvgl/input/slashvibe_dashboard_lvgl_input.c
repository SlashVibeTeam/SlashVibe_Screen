#include "slashvibe_dashboard_lvgl.h"

#include "../internal/slashvibe_dashboard_lvgl_internal.h"

bool sv_dashboard_lvgl_handle_key(sv_dashboard_lvgl_t *renderer,
                                  uint32_t key)
{
    if(!sv_dashboard_lvgl_internal_is_initialized(renderer)) return false;

    sv_dashboard_core_page_t page =
        sv_dashboard_lvgl_internal_page(renderer);
    if(page == SV_DASHBOARD_CORE_PAGE_DETAIL) {
        if(key == LV_KEY_LEFT || key == LV_KEY_ESC) {
            sv_dashboard_lvgl_internal_emit_input(
                renderer, SV_DASHBOARD_LOCAL_INPUT_BACK);
        } else if(key == LV_KEY_UP) {
            sv_dashboard_lvgl_internal_emit_input(
                renderer, SV_DASHBOARD_LOCAL_INPUT_SCROLL_UP);
        } else if(key == LV_KEY_DOWN) {
            sv_dashboard_lvgl_internal_emit_input(
                renderer, SV_DASHBOARD_LOCAL_INPUT_SCROLL_DOWN);
        } else if(key == LV_KEY_ENTER) {
            sv_dashboard_lvgl_internal_emit_input(
                renderer, SV_DASHBOARD_LOCAL_INPUT_ACTIVATE);
        } else if(key == LV_KEY_RIGHT) {
            sv_dashboard_lvgl_internal_emit_input(
                renderer, SV_DASHBOARD_LOCAL_INPUT_DETAIL_RIGHT);
        } else {
            return false;
        }
        return true;
    }

    if(page == SV_DASHBOARD_CORE_PAGE_DIAGNOSTICS) {
        if(key == LV_KEY_LEFT || key == LV_KEY_ESC || key == LV_KEY_RIGHT) {
            sv_dashboard_lvgl_internal_emit_input(
                renderer, SV_DASHBOARD_LOCAL_INPUT_BACK);
            return true;
        }
        return false;
    }

    if(key == LV_KEY_UP) {
        sv_dashboard_lvgl_internal_emit_input(
            renderer, SV_DASHBOARD_LOCAL_INPUT_FOCUS_PREV);
    } else if(key == LV_KEY_DOWN) {
        sv_dashboard_lvgl_internal_emit_input(
            renderer, SV_DASHBOARD_LOCAL_INPUT_FOCUS_NEXT);
    } else if(key == LV_KEY_RIGHT) {
        sv_dashboard_lvgl_internal_emit_input(
            renderer, SV_DASHBOARD_LOCAL_INPUT_OPEN_DETAIL);
    } else if(key == LV_KEY_LEFT || key == LV_KEY_ESC) {
        sv_dashboard_lvgl_internal_emit_input(
            renderer, SV_DASHBOARD_LOCAL_INPUT_BACK);
    } else {
        return false;
    }
    return true;
}
