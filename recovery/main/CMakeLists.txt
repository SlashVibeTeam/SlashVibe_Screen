include("${CMAKE_CURRENT_LIST_DIR}/../../components/bsp/usb_device_sources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../components/sv_hostlink/sources.cmake")
idf_component_register(
    SRCS
        ${SV_CTL1_SOURCES}
        "../../components/sv_hostlink/src/transport/usb_frame_tx.c"
        "../../components/sv_hostlink/src/maintenance/maintenance_frame.c"
        "../../components/sv_hostlink/src/protocol.c"
        "recovery_ctl1.c"
        "recovery_main.c"
        "recovery_display.c"
        "recovery_protocol.c"
        "recovery_usb.c"
    INCLUDE_DIRS
        "."
        "${SV_BSP_USB_RECOVERY_CONFIG_DIR}"
        "../../components/sv_hostlink/include"
    REQUIRES
        sv_usb_hdlc sv_ota bsp debug
        esp_timer
        app_update
        esp_driver_gpio
        esp_partition
        esp_hw_support
        esp_lcd
        espressif__esp_lcd_st7701
        esp_tinyusb
        mbedtls
        nvs_flash
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE SLASHVIBE_RECOVERY_BUILD=1)

idf_component_get_property(tinyusb_lib espressif__tinyusb COMPONENT_LIB)
target_include_directories(${tinyusb_lib} BEFORE PRIVATE
    "${SV_BSP_USB_RECOVERY_CONFIG_DIR}"
    "${SV_BSP_USB_INCLUDE_DIR}"
)

include("${CMAKE_CURRENT_LIST_DIR}/../../components/bsp/sv_tinyusb_patch.cmake")
sv_apply_tinyusb_patch(src/class/cdc/cdc_device.c sv_cdc_rx.c
    "${CMAKE_CURRENT_LIST_DIR}/../../components/bsp/tinyusb_cdc_rx.patch")
