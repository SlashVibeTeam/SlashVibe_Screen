cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "0.1.0")
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../components/sv_usb_hdlc"
    "${CMAKE_CURRENT_LIST_DIR}/../components/bsp"
    "${CMAKE_CURRENT_LIST_DIR}/../components/debug"
    "${CMAKE_CURRENT_LIST_DIR}/../components/sv_ota"
    "${CMAKE_CURRENT_LIST_DIR}/../components/espressif__esp_lcd_st7701"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(slashvibe_recovery)
