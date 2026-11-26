function(sv_md_span_background target)
    get_target_property(sources ${target} SOURCES)
    get_target_property(source_dir ${target} SOURCE_DIR)
    set(original "")
    foreach(source IN LISTS sources)
        if(source MATCHES "src/widgets/span/lv_span[.]c$")
            set(original "${source}")
        endif()
    endforeach()
    if(NOT original)
        message(FATAL_ERROR "Markdown span source not found")
    endif()
    get_filename_component(path "${original}" ABSOLUTE BASE_DIR "${source_dir}")
    get_filename_component(include_dir "${path}" DIRECTORY)
    file(READ "${path}" patched)
    set(anchor [[            lv_draw_label(layer, &label_draw_dsc, &a);]])
    string(FIND "${patched}" "${anchor}" offset)
    if(offset EQUAL -1)
        message(FATAL_ERROR "LVGL span changed; review Markdown inline background extension")
    endif()
    string(REPLACE "${anchor}" [[            /* Markdown inline code: one background rectangle per wrapped snippet.
             * No document copy, object creation, or text layout in this path. */
            lv_style_value_t md_bg, md_opa;
            if(lv_style_get_prop(&pinfo->span->style, LV_STYLE_BG_OPA, &md_opa) == LV_STYLE_RES_FOUND && md_opa.num &&
               lv_style_get_prop(&pinfo->span->style, LV_STYLE_BG_COLOR, &md_bg) == LV_STYLE_RES_FOUND) {
                lv_draw_rect_dsc_t md_rect;
                lv_draw_rect_dsc_init(&md_rect);
                md_rect.bg_color = md_bg.color;
                md_rect.bg_opa = LV_OPA_MIX2(md_opa.num, obj_opa);
                md_rect.radius = 4;
                lv_draw_rect(layer, &md_rect, &a);
            }
            lv_draw_label(layer, &label_draw_dsc, &a);]] patched "${patched}")
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/sv_md_span.c")
    set(previous "")
    if(EXISTS "${generated}")
        file(READ "${generated}" previous)
    endif()
    if(NOT previous STREQUAL patched)
        file(WRITE "${generated}" "${patched}")
    endif()
    list(REMOVE_ITEM sources "${original}")
    list(APPEND sources "${generated}")
    set_property(TARGET ${target} PROPERTY SOURCES "${sources}")
    target_include_directories(${target} PRIVATE "${include_dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")

endfunction()

function(sv_lvgl_unicode_spaces target)
    get_target_property(applied ${target} SV_LVGL_UNICODE_SPACES)
    if(applied)
        return()
    endif()
    get_target_property(sources ${target} SOURCES)
    get_target_property(source_dir ${target} SOURCE_DIR)
    # LVGL has included U+202F / U+205F in the range of zero-width characters. The font resources already contain these two types.
    # It is noted that blanks should be treated the same; measurements and drawings must be consistent, otherwise the spacing will still be lost after the font library is applied.
    # Only source code copies are generated for the build directory, without modifying the upstream files in managed_components.
    foreach(relative IN ITEMS "src/font/lv_font.c" "src/draw/lv_draw_label.c")
        set(original "")
        foreach(source IN LISTS sources)
            if(source MATCHES "${relative}$")
                set(original "${source}")
            endif()
        endforeach()
        if(NOT original)
            message(FATAL_ERROR "LVGL ${relative} not found; review Unicode space compatibility")
        endif()
        get_filename_component(path "${original}" ABSOLUTE BASE_DIR "${source_dir}")
        get_filename_component(include_dir "${path}" DIRECTORY)
        get_filename_component(filename "${path}" NAME)
        file(READ "${path}" patched)
        set(anchor [[#include "../misc/lv_text_private.h"]])
        string(FIND "${patched}" "${anchor}" offset)
        string(REGEX MATCHALL "lv_text_is_marker[(]" marker_calls "${patched}")
        list(LENGTH marker_calls marker_count)
        if(filename STREQUAL "lv_font.c")
            set(expected_count 1)
        else()
            set(expected_count 3)
        endif()
        if(offset EQUAL -1 OR NOT marker_count EQUAL expected_count)
            message(FATAL_ERROR "LVGL ${filename} changed; review Unicode space compatibility")
        endif()
        string(REPLACE "lv_text_is_marker(" "sv_md_text_is_marker(" patched "${patched}")
        string(REPLACE "${anchor}" [[#include "../misc/lv_text_private.h"

/* Visible Unicode spaces retain their font advance; other markers stay unchanged. */
static inline bool sv_md_text_is_marker(uint32_t letter)
{
    if(letter == 0x202F || letter == 0x205F) return false;
    return lv_text_is_marker(letter);
}]] patched "${patched}")
        # Only the source code file name should be preserved, as it will be matched with the optimization options in lv_font.c for device construction.
        set(generated "${CMAKE_CURRENT_BINARY_DIR}/sv_md_lvgl/${target}/${filename}")
        set(previous "")
        if(EXISTS "${generated}")
            file(READ "${generated}" previous)
        endif()
        if(NOT previous STREQUAL patched)
            file(WRITE "${generated}" "${patched}")
        endif()
        list(REMOVE_ITEM sources "${original}")
        list(APPEND sources "${generated}")
        target_include_directories(${target} PRIVATE "${include_dir}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    endforeach()
    set_property(TARGET ${target} PROPERTY SOURCES "${sources}")
    set_property(TARGET ${target} PROPERTY SV_LVGL_UNICODE_SPACES TRUE)
endfunction()
