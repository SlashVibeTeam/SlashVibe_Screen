idf_component_register(
    SRCS streaming.c udisp.c
    INCLUDE_DIRS include
    REQUIRES esp_lvgl_adapter
    PRIV_REQUIRES bsp debug esp_driver_jpeg freertos sv_ota sv_ui_runtime)

# Only the reviewed JPEG decoder gets the P4-specific cache and DMA descriptor handling.
if(CONFIG_IDF_TARGET_ESP32P4 AND CONFIG_SOC_JPEG_DECODE_SUPPORTED)
    idf_component_get_property(jpeg_dir esp_driver_jpeg COMPONENT_DIR)
    set(jpeg_decoder "${jpeg_dir}/jpeg_decode.c")
    set(idf_version "${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}.${IDF_VERSION_PATCH}")
    if(idf_version STREQUAL "5.5.4" AND EXISTS "${jpeg_decoder}")
        file(SHA256 "${jpeg_decoder}" jpeg_digest)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${jpeg_decoder}")
    endif()
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.18" AND
       jpeg_digest STREQUAL "f8567d62f791ac2f5bbea9d3e01e5bf0a394459b04b043bcc1f19aa55436636a")
        idf_component_get_property(jpeg_lib esp_driver_jpeg COMPONENT_LIB)
        set_property(SOURCE "${jpeg_decoder}" TARGET_DIRECTORY "${jpeg_lib}"
                     APPEND PROPERTY COMPILE_OPTIONS
                     "-include" "${CMAKE_CURRENT_LIST_DIR}/jpeg_decoder_memory.h")
    else()
        message(WARNING "Using the original JPEG cache sync and descriptor allocation for this ESP-IDF or CMake version")
    endif()
endif()
