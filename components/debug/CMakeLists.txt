set(debug_sources src/usb_device_diag.c)
set(debug_public_requires "")
set(debug_private_requires bsp freertos log)
idf_build_get_property(debug_project PROJECT_NAME)
# Recovery only uses the minimum USB diagnostic output, and does not include commands for regular firmware maintenance.
if(NOT debug_project STREQUAL "slashvibe_recovery")
    include("${CMAKE_CURRENT_LIST_DIR}/commands.cmake")
    list(APPEND debug_sources src/sv_debug_usb.c ${debug_command_sources} ${debug_device_command_sources}
         src/status/usb_device_status.c
         src/hardware/restart.c
         src/audio/slashvibe_aw_speaker_playback.c)
    list(APPEND debug_private_requires sv_mic esp_timer esp_system app_update esp_app_format heap esp_lvgl_adapter esp_mm esp_psram esp_driver_ppa esp_hw_support hal esp_lcd sv_sound_feedback)
    list(APPEND debug_public_requires sv_ota sv_hostlink sv_settings sv_ui_runtime)
endif()
idf_component_register(SRCS ${debug_sources} INCLUDE_DIRS include PRIV_INCLUDE_DIRS private
                       REQUIRES ${debug_public_requires}
                       PRIV_REQUIRES ${debug_private_requires})

if(NOT debug_project STREQUAL "slashvibe_recovery" AND NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_component_optional_requires(PRIVATE usb_host_cdc_acm usb)
endif()

if(NOT debug_project STREQUAL "slashvibe_recovery")
    include("${CMAKE_CURRENT_LIST_DIR}/display.cmake")
endif()
