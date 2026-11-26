include("${CMAKE_CURRENT_LIST_DIR}/sources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/runtime_sources.cmake")
idf_component_register(SRCS src/maintenance/screen_capture.c ${SV_HOSTLINK_RUNTIME_SOURCES} src/transport/usb_cdc_runtime.c ${SV_CTL1_SOURCES} src/messages/snapshot/decode.c src/protocol.c src/messages/snapshot/reassemble.c src/messages/snapshot/channel.c src/slashvibe_hostlink_types.c src/slashvibe_utf8.c
                       INCLUDE_DIRS include
                       REQUIRES sv_usb_hdlc sv_input sv_mic sv_sound_feedback
                       PRIV_REQUIRES log sv_ota bsp freertos sv_settings esp_timer esp_system app_update esp_app_format)

set_source_files_properties(src/session/slashvibe_hostlink.c PROPERTIES
    COMPILE_OPTIONS "-Werror=frame-larger-than=4096")

target_compile_definitions(${COMPONENT_LIB} PRIVATE SLASHVIBE_OTA_UI=1)
if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL AND NOT CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLASHVIBE_UI_ASSET_OTA=1)
endif()
