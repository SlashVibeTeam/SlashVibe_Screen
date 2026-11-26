# Keep the LVGL 9.4 change scoped to tile geometry. Task creation, dependency
# checks, worker dispatch, clipping and flush ownership remain in LVGL.
function(slashvibe_lvgl_column_tiles target lvgl_root)
    get_target_property(_sources ${target} SOURCES)
    set(_original "")
    foreach(_source IN LISTS _sources)
        if(_source MATCHES "(^|/)src/core/lv_refr\\.c$")
            set(_original "${_source}")
        endif()
    endforeach()
    if(_original STREQUAL "")
        message(FATAL_ERROR "${target}: LVGL refresh source not found for column tiles")
    endif()
    set(_input "${lvgl_root}/src/core/lv_refr.c")
    file(READ "${_input}" _content)
    set(_needle [=[            lv_area_set(&tile_area, area_p->x1, area_p->y1 + i * tile_h,
                        area_p->x2, area_p->y1 + (i + 1) * tile_h - 1);]=])
    string(FIND "${_content}" "${_needle}" _position)
    if(_position EQUAL -1)
        message(FATAL_ERROR "LVGL tile geometry changed; review column tiling before upgrading LVGL")
    endif()
    set(_replacement [=[            /* Split narrow partial buffers across their width so a text line
             * is not rasterized repeatedly in several short horizontal strips. */
            if(sv_lvgl_column_tiles && sv_lvgl_column_tile_display == disp_refr &&
               sv_lvgl_damage_pixels >= sv_lvgl_column_min_pixels &&
               disp_refr->render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL &&
               lv_area_get_width(area_p) > lv_area_get_height(area_p) &&
               lv_area_get_width(area_p) >= (int32_t)tile_cnt) {
                atomic_fetch_add_explicit(&sv_lvgl_column_tiles_used, 1U, memory_order_relaxed);
                int32_t tile_w = lv_area_get_width(area_p) / (int32_t)tile_cnt;
                lv_area_set(&tile_area, area_p->x1 + (int32_t)i * tile_w, area_p->y1,
                            i == tile_cnt - 1 ? area_p->x2 : area_p->x1 + (int32_t)(i + 1) * tile_w - 1,
                            area_p->y2);
            }
            else {
                lv_area_set(&tile_area, area_p->x1, area_p->y1 + i * tile_h,
                            area_p->x2, area_p->y1 + (i + 1) * tile_h - 1);
            }]=])
    string(REPLACE "${_needle}" "${_replacement}" _content "${_content}")
    set(_damage_needle "        lv_area_t inv_a = disp_refr->inv_areas[i];")
    string(FIND "${_content}" "${_damage_needle}" _damage_position)
    if(_damage_position EQUAL -1)
        message(FATAL_ERROR "LVGL damage iteration changed; review adaptive tiling")
    endif()
    string(REPLACE "${_damage_needle}"
        "${_damage_needle}\n        sv_lvgl_damage_pixels = lv_area_get_size(&inv_a);"
        _content "${_content}")
    # A private project control, changed only from the UI task between frames.
    set(_content "#include <stdbool.h>\n#include <stdint.h>\n#include <stddef.h>\n#include <stdatomic.h>\nbool sv_lvgl_column_tiles = false;\nvoid *sv_lvgl_column_tile_display = NULL;\nuint32_t sv_lvgl_column_min_pixels = 0;\n_Atomic uint32_t sv_lvgl_column_tiles_used = 0;\nstatic uint32_t sv_lvgl_damage_pixels;\n${_content}")
    set(_generated "${CMAKE_CURRENT_BINARY_DIR}/column_tiles/${target}/lv_refr.c")
    get_filename_component(_generated_dir "${_generated}" DIRECTORY)
    file(MAKE_DIRECTORY "${_generated_dir}")
    file(WRITE "${_generated}" "${_content}")
    list(REMOVE_ITEM _sources "${_original}")
    list(APPEND _sources "${_generated}")
    set_property(TARGET ${target} PROPERTY SOURCES "${_sources}")
    target_include_directories(${target} PRIVATE "${lvgl_root}/src/core")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_input}")
endfunction()
