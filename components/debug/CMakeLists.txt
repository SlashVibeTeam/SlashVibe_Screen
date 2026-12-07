include("${CMAKE_CURRENT_LIST_DIR}/commands.cmake")
idf_component_register(
    SRCS src/usb_device_diag.c src/sv_debug_usb.c ${debug_command_sources} ${debug_device_command_sources}
         src/status/usb_device_status.c src/hardware/restart.c src/audio/slashvibe_aw_speaker_playback.c
    INCLUDE_DIRS include PRIV_INCLUDE_DIRS private
    REQUIRES sv_ota sv_hostlink sv_settings sv_ui_runtime
    PRIV_REQUIRES bsp freertos log sv_mic esp_timer esp_system app_update esp_app_format heap
                  esp_lvgl_adapter esp_mm esp_psram esp_driver_ppa esp_hw_support hal esp_lcd sv_sound_feedback)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_component_optional_requires(PRIVATE usb_host_cdc_acm usb)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/display.cmake")
