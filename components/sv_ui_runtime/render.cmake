# The adaptation and link packaging required for normal rendering are handled by the selected UI components, while the simulator remains independently registered.
target_sources(${COMPONENT_LIB} PRIVATE
    src/render/slashvibe_draw_memory.c
    src/render/slashvibe_lvgl_label_snapshot.c
    src/render/display_blend_accel.c)

if(CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE OR CONFIG_SLASHVIBE_LVGL_COLUMN_TILES)
    idf_component_get_property(lvgl_component_lib lvgl__lvgl COMPONENT_LIB)
    idf_component_get_property(lvgl_component_path lvgl__lvgl COMPONENT_DIR)
    include("${CMAKE_CURRENT_LIST_DIR}/../esp_lvgl_adapter/cmake/lvgl_column_tiles.cmake")
    slashvibe_lvgl_column_tiles(${lvgl_component_lib} "${lvgl_component_path}")
endif()
# Snapshot mutable DOTS text before parallel draw workers consume it.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,-u,__wrap_lv_draw_label" "-Wl,--wrap=lv_draw_label")
