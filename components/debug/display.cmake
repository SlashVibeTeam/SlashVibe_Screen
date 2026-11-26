# The normal firmware project shows comparison with performance diagnostics; Recovery is not included.
target_sources(${COMPONENT_LIB} PRIVATE
    src/display/graphics_command.c
    src/display/slashvibe_perf_tools.c src/display/fade_bench.c
    src/display/motion_demo.c src/display/demo_auto_mode.c
    src/display/usb_debug_image_runtime.c assets/logos.c
    src/display/aurora.c src/display/aurora_test_control.c src/display/usb_debug_aurora_adapter.c
    src/hardware/display_ppa_srm_diag.c src/hardware/board_psram_diag.c
    src/hardware/main_lcd_debug.c src/hardware/usb_lcd_start_runtime.c
    src/hardware/small_spi_lcd.c src/hardware/boot_diagnostics.c
    src/display/bringup.c)

if(CONFIG_SLASHVIBE_DRAW_PROBE_ENABLE)
    target_sources(${COMPONENT_LIB} PRIVATE src/display/slashvibe_draw_probe.c src/display/slashvibe_parallel_draw.c)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-u,__wrap_lv_thread_init" "-Wl,--wrap=lv_thread_init")
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-u,__wrap_lv_draw_sw_fill")
    foreach(draw_function fill border box_shadow letter label image layer line arc triangle mask_rect)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=lv_draw_sw_${draw_function}")
    endforeach()
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=lv_draw_dispatch_wait_for_request")
    foreach(text_function lv_font_get_glyph_dsc lv_font_get_glyph_bitmap lv_draw_sw_blend)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${text_function}")
    endforeach()
endif()
