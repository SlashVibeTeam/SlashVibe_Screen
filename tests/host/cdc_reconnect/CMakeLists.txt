cmake_minimum_required(VERSION 3.18)
project(screen_cdc_reconnect LANGUAGES C CXX)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(components "${root}/components")
set(sv_hdlc_target sv_usb_hdlc)
add_library(sv_usb_hdlc STATIC "${components}/sv_usb_hdlc/sv_usb_hdlc.cc")
target_compile_options(sv_usb_hdlc PRIVATE -fsanitize=address,undefined)
target_include_directories(sv_usb_hdlc PUBLIC "${components}/sv_usb_hdlc/include")
include("${components}/sv_usb_hdlc/pigweed.cmake")

set(bsp_usb "${components}/bsp/src/usb_device")
set(transport "${components}/sv_hostlink/src/transport")
set(maintenance "${components}/sv_hostlink/src/maintenance")
add_executable(cdc_reconnect reconnect_test.c "${bsp_usb}/cdc_rx.c"
    "${transport}/usb_cdc_runtime.c" "${transport}/usb_cdc_dispatcher.c"
    "${components}/sv_hostlink/src/protocol.c"
    "${maintenance}/maintenance_frame.c" "${maintenance}/endpoints/usb_ota_binary_adapter.c")
target_compile_features(cdc_reconnect PRIVATE c_std_11)
target_compile_options(cdc_reconnect PRIVATE -Wall -Wextra -Werror
    -fsanitize=address,undefined -include "${CMAKE_CURRENT_LIST_DIR}/ports.h")
target_link_options(cdc_reconnect PRIVATE -fsanitize=address,undefined)
target_include_directories(cdc_reconnect PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/stubs"
    "${bsp_usb}" "${components}/bsp/include" "${components}/sv_hostlink/include"
    "${components}/sv_mic/include" "${components}/sv_ota/include")
target_link_libraries(cdc_reconnect PRIVATE sv_usb_hdlc)
