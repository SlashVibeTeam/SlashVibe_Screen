cmake_minimum_required(VERSION 3.18)
project(uac_transfer_test C)
get_filename_component(uac "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(tinyusb "${uac}/../../managed_components/espressif__tinyusb" ABSOLUTE)

# Run the firmware's backport on a build-local copy of the locked Audio class.
function(idf_component_get_property result component property)
    if(NOT component STREQUAL "espressif__tinyusb" OR NOT property STREQUAL "COMPONENT_DIR")
        message(FATAL_ERROR "Unexpected IDF component lookup")
    endif()
    set(${result} "${tinyusb}" PARENT_SCOPE)
endfunction()

set(tinyusb_lib uac_transfer_test)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sdkconfig.h" "/* See host tusb_config.h. */\n")
add_executable(uac_transfer_test transfer_test.c
    "${tinyusb}/src/common/tusb_fifo.c" "${tinyusb}/src/class/audio/audio_device.c")
target_include_directories(uac_transfer_test PRIVATE
    . "${CMAKE_CURRENT_BINARY_DIR}" "${tinyusb}/src" "${uac}/tusb_uac")
# Use TinyUSB's packed descriptor reads on ARM hosts as on the RISC-V P4.
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(uac_transfer_test PRIVATE -U__ARM_FEATURE_UNALIGNED)
endif()
include("${uac}/tinyusb_audio_backport.cmake")
