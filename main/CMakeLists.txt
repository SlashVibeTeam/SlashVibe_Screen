include("${CMAKE_CURRENT_LIST_DIR}/../components/bsp/usb_device_sources.cmake")

idf_build_get_property(selected_app SV_APP)
if(NOT selected_app)
    set(selected_app dashboard)
endif()
set(app_dir "${CMAKE_CURRENT_LIST_DIR}/../apps/${selected_app}")
include("${app_dir}/CMakeLists.txt")

# ESP-IDF Native configuration entry: Only the optional Kconfig of the selected application is found.
set(app_kconfig)
if(EXISTS "${app_dir}/Kconfig")
    set(app_kconfig KCONFIG_PROJBUILD "${app_dir}/Kconfig")
endif()

idf_build_get_property(v6_smoke SV_V6_SMOKE)
set(test_requires)
if(v6_smoke)
    # Kconfig is unavailable during dependency expansion. Check the smoke profile at configuration.
    if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL)
        message(FATAL_ERROR "SV_V6_SMOKE requires the Screen V6 board profile")
    endif()
    list(APPEND test_requires tests)
endif()

set(build_identity_requires)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../components/slashvibe_build_identity/CMakeLists.txt")
    list(APPEND build_identity_requires slashvibe_build_identity)
endif()

idf_component_register(
    ${app_kconfig}
    SRCS
        main.c
        ${app_sources}
        slashvibe_app_runtime.c
        ota/boot_health_bindings.c
        slashvibe_boot_services.c
        slashvibe_boot_timeline.c
        slashvibe_board_boot.c
        ui/display_bindings.c
        ui/runtime_bindings.c
        ui/display_start.c
        settings/platform.c
        audio/feedback_bindings.c
        hostlink/cdc_bindings.c
        maintenance/command_bindings.c
        maintenance/capture_bindings.c
        maintenance/device_bindings.c
        maintenance/status_bindings.c
        maintenance/line_bindings.c
        maintenance/adapters/usb_debug_basic_adapters.c
        maintenance/adapters/usb_debug_demo_adapters.c
        maintenance/adapters/usb_debug_input_adapters.c
        maintenance/adapters/usb_debug_lcd_adapters.c
        maintenance/adapters/usb_debug_lcd_start_adapters.c
        maintenance/adapters/usb_debug_main_lcd_adapters.c
        maintenance/adapters/usb_debug_main_start_adapters.c
        maintenance/adapters/usb_debug_main_video_adapters.c
        maintenance/adapters/usb_debug_perf_adapters.c
        maintenance/adapters/usb_debug_raw_adapters.c
        usb_device_state.c
        hostlink/transport_bindings.c
        ota/session_bindings.c
        ui/lifecycle_bindings.c
        ui/ota_display_events.c
    PRIV_INCLUDE_DIRS "${SV_BSP_USB_NORMAL_CONFIG_DIR}" ${app_include_dirs} "../apps/include"
    INCLUDE_DIRS .
    REQUIRES sv_ui_runtime sv_hostlink nvs_flash app_update esp_partition mbedtls lvgl__lvgl ${app_requires} sv_mic sv_settings esp_driver_gpio esp_driver_spi esp_lcd esp_lvgl_adapter esp_tinyusb usb usb_host_cdc_acm esp_psram esp_mm esp_driver_ppa
    PRIV_REQUIRES sv_streaming spi_flash espressif__esp_lcd_st7701 bsp debug sv_sound_feedback sv_input sv_ota ${test_requires} ${build_identity_requires})

idf_component_get_property(tinyusb_lib espressif__tinyusb COMPONENT_LIB)
target_include_directories(${tinyusb_lib} BEFORE PRIVATE "${SV_BSP_USB_NORMAL_CONFIG_DIR}" "${SV_BSP_USB_INCLUDE_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}/../components/usb_device_uac/tusb_uac")

include("${CMAKE_CURRENT_LIST_DIR}/../components/bsp/sv_tinyusb_patch.cmake")
sv_apply_tinyusb_patch(src/class/cdc/cdc_device.c sv_cdc_rx.c
    "${CMAKE_CURRENT_LIST_DIR}/../components/bsp/tinyusb_cdc_rx.patch")
if(CONFIG_SLASHVIBE_BOARD_SCREEN_P4)
    sv_apply_tinyusb_patch(src/class/vendor/vendor_device.c sv_vendor_rx.c
        "${CMAKE_CURRENT_LIST_DIR}/../components/sv_streaming/tinyusb_vendor_rx.patch")
endif()

if(CONFIG_SLASHVIBE_USB_AUDIO_ENABLE)
    include("${CMAKE_CURRENT_LIST_DIR}/../components/usb_device_uac/tinyusb_audio_backport.cmake")
endif()

target_compile_definitions(${COMPONENT_LIB} PRIVATE SV_DETAIL_MARKDOWN_ENABLE=1)

# OTA workflow UI: docs/development/cross_device_protocol.md.
target_compile_definitions(${COMPONENT_LIB} PRIVATE SLASHVIBE_OTA_UI=1)

target_compile_definitions(${COMPONENT_LIB} PRIVATE SV_SELECTED_APP_NAME="${selected_app}")

# The quick check only captures the playback input of itself; the default firmware is not included in the test wiring.
target_compile_definitions(${COMPONENT_LIB} PRIVATE SV_V6_SMOKE=$<BOOL:${v6_smoke}>)
