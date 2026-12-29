include("${CMAKE_CURRENT_LIST_DIR}/usb_device_sources.cmake")
set(bsp_sources src/board_led/board_led.c src/pogo_power/pogo_power.c src/mic_rx/uart.c src/mic_rx/i2s.c
    src/speaker/speaker_lifecycle.c src/speaker/speaker_playback.c src/speaker/speaker_i2s.c
    src/mic_tx_usb/runtime.c)
if(CONFIG_SLASHVIBE_BOARD_SCREEN_P4)
    list(APPEND bsp_sources ${SV_BSP_USB_DEVICE_SOURCES} src/usb_device/audio.c
        src/display/lvgl_port/lvgl_port.c src/display/diagnostic_panel.c src/display/native_panel.c
        src/display/port_lifecycle.c src/display/backlight.c src/display/gpio_control.c src/display/boe_3_97_profile.c)
    set(bsp_usb_config "${SV_BSP_USB_NORMAL_CONFIG_DIR}")
endif()
idf_component_register(SRCS ${bsp_sources} INCLUDE_DIRS include ${bsp_usb_config}
                       PRIV_INCLUDE_DIRS private
                       REQUIRES esp_lcd esp_driver_gpio usb_device_uac slashvibe_tx_usb_maintenance
                       PRIV_REQUIRES esp_driver_ledc esp_hw_support freertos log esp_driver_uart esp_driver_i2s esp_timer)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    # Track pin files included by rsource when configuring incremental builds.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/Kconfig"
        "${CMAKE_CURRENT_LIST_DIR}/boards/v6/Kconfig.pins"
        "${CMAKE_CURRENT_LIST_DIR}/boards/v7/Kconfig.pins")

    if(CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL AND CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
        message(FATAL_ERROR "Screen V7 (ESP32-P4NRW32X) requires an ESP32-P4 v3.x sdkconfig")
    endif()
    if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL AND NOT CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
        message(FATAL_ERROR "Screen V6 requires an ESP32-P4 pre-v3.0 sdkconfig")
    endif()
    idf_component_optional_requires(PRIVATE usb usb_host_cdc_acm)
    if(CONFIG_SLASHVIBE_BOARD_SCREEN_P4)
        idf_build_get_property(bsp_build_components BUILD_COMPONENTS)
        if(NOT "espressif__tinyusb" IN_LIST bsp_build_components AND NOT "tinyusb" IN_LIST bsp_build_components)
            message(FATAL_ERROR "USB BSP requires TinyUSB in the firmware dependency manifest")
        endif()
        if(NOT "esp_lvgl_adapter" IN_LIST bsp_build_components)
            message(FATAL_ERROR "Screen P4 display requires esp_lvgl_adapter")
        endif()
        idf_component_optional_requires(PUBLIC espressif__tinyusb tinyusb esp_lvgl_adapter)
        idf_component_optional_requires(PRIVATE espressif__esp_tinyusb esp_tinyusb espressif__esp_lcd_st7701)
    endif()
endif()
