if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL AND
   CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP)
    message(FATAL_ERROR
        "V6 rendering requires CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP=n. Regenerate the build sdkconfig from the board defaults.")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/views.cmake")
idf_component_register(SRCS ${SV_SYSTEM_VIEW_SOURCES}
                            src/runtime/slashvibe_ui_runtime.c src/runtime/display_runtime_animation.c
                            src/fonts/slashvibe_ui_fonts.c src/fonts/slashvibe_ui_resource_health.c
                            src/display/boot_backlight.c src/display/capture.c src/display/slashvibe_brightness_runtime.c
                            src/display/slashvibe_host_display_runtime.c
                            src/display/display_lifecycle.c src/display/display_lifecycle_phase_rules.c
                       INCLUDE_DIRS include
                       REQUIRES lvgl__lvgl sv_input
                       PRIV_REQUIRES freertos esp_timer esp_lcd
                                     esp_lvgl_adapter bsp sv_settings esp_driver_ppa esp_mm esp_psram esp_hw_support)

set(SLASHVIBE_UI_ASSET_SOURCE_DIR "${PROJECT_DIR}/assets/ui_pack")
foreach(required_asset cjk16.bin cjk24.bin cjk26.bin cjk32.bin manifest.txt)
    if(NOT EXISTS "${SLASHVIBE_UI_ASSET_SOURCE_DIR}/${required_asset}")
        message(FATAL_ERROR
            "Missing ${required_asset}; run tools/assets/build_ui_asset_sources.sh before configuring")
    endif()
endforeach()

foreach(asset cjk16.bin cjk24.bin cjk26.bin cjk32.bin manifest.txt)
    target_add_binary_data(${COMPONENT_LIB}
        "${SLASHVIBE_UI_ASSET_SOURCE_DIR}/${asset}" BINARY
        RENAME_TO "slashvibe_ui_${asset}")
endforeach()

# Visible Unicode spaces also occur in plain system/application labels.
include("${CMAKE_CURRENT_LIST_DIR}/../esp_lvgl_adapter/cmake/lvgl_text_compat.cmake")
idf_component_get_property(ui_lvgl lvgl__lvgl COMPONENT_LIB)
sv_lvgl_unicode_spaces(${ui_lvgl})

include("${CMAKE_CURRENT_LIST_DIR}/render.cmake")
