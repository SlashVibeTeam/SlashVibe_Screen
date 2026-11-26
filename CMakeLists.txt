# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

option(SV_V6_SMOKE "Compile V6 board smoke checks" OFF)

set(SV_APP dashboard CACHE STRING "Directory name of the P4 application under apps/")
if(NOT SV_APP MATCHES "^[A-Za-z0-9_][A-Za-z0-9_-]*$" OR
   NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/apps/${SV_APP}/CMakeLists.txt")
    message(FATAL_ERROR "Unknown Screen application '${SV_APP}': expected apps/<name>/CMakeLists.txt")
endif()
message(STATUS "Screen application: ${SV_APP}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

idf_build_set_property(MINIMAL_BUILD ON)
idf_build_set_property(SV_APP "${SV_APP}")
idf_build_set_property(SV_V6_SMOKE "${SV_V6_SMOKE}")
set(EXTRA_COMPONENT_DIRS)
if(SV_V6_SMOKE)
    list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/tests")
endif()
set(app_components "${CMAKE_CURRENT_LIST_DIR}/apps/${SV_APP}/components")
if(IS_DIRECTORY "${app_components}")
    list(APPEND EXTRA_COMPONENT_DIRS "${app_components}")
endif()

add_compile_options(-Wno-format)
project(lvgl_demo_v9)
