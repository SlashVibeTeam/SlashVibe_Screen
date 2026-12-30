cmake_minimum_required(VERSION 3.22)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

project(slashvibe_screen_simulator C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

get_filename_component(_screen_default "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(SLASHVIBE_SCREEN_SOURCE_ROOT "${_screen_default}"
    CACHE PATH "Screen source root containing components and main assets")

set(SLASHVIBE_LVGL_SOURCE_ROOT "$ENV{SLASHVIBE_LVGL_SOURCE_ROOT}"
    CACHE PATH "Optional path to an LVGL 9.4.0 source tree")

function(slashvibe_lvgl_version root result)
    set(${result} "" PARENT_SCOPE)
    if(NOT EXISTS "${root}/CMakeLists.txt" OR NOT EXISTS "${root}/lvgl.h" OR
       NOT EXISTS "${root}/lv_version.h" OR NOT IS_DIRECTORY "${root}/src")
        return()
    endif()

    file(READ "${root}/lv_version.h" version_header)
    set(version_parts)
    foreach(part IN ITEMS MAJOR MINOR PATCH)
        string(REGEX MATCH "#[ \t]*define[ \t]+LVGL_VERSION_${part}[ \t]+([0-9]+)"
            version_macro "${version_header}")
        if(NOT version_macro)
            return()
        endif()
        list(APPEND version_parts "${CMAKE_MATCH_1}")
    endforeach()
    list(JOIN version_parts "." version)
    if(version_header MATCHES "#[ \t]*define[ \t]+LVGL_VERSION_INFO[ \t]+\"([^\"]+)\"")
        string(APPEND version "-${CMAKE_MATCH_1}")
    endif()
    set(${result} "${version}" PARENT_SCOPE)
endfunction()

set(_lvgl_version "9.4.0")
set(_lvgl_root "")
if(NOT SLASHVIBE_LVGL_SOURCE_ROOT STREQUAL "")
    get_filename_component(_lvgl_root "${SLASHVIBE_LVGL_SOURCE_ROOT}" ABSOLUTE)
    slashvibe_lvgl_version("${_lvgl_root}" _local_lvgl_version)
    if(_local_lvgl_version STREQUAL "")
        message(FATAL_ERROR
            "Invalid SLASHVIBE_LVGL_SOURCE_ROOT '${_lvgl_root}'. "
            "Expected a complete LVGL ${_lvgl_version} source tree.")
    elseif(NOT _local_lvgl_version STREQUAL _lvgl_version)
        message(FATAL_ERROR
            "SLASHVIBE_LVGL_SOURCE_ROOT '${_lvgl_root}' has LVGL ${_local_lvgl_version}. "
            "The simulator requires LVGL ${_lvgl_version}.")
    endif()
else()
    set(_managed_lvgl "${SLASHVIBE_SCREEN_SOURCE_ROOT}/managed_components/lvgl__lvgl")
    slashvibe_lvgl_version("${_managed_lvgl}" _local_lvgl_version)
    if(_local_lvgl_version STREQUAL _lvgl_version)
        set(_lvgl_root "${_managed_lvgl}")
    elseif(EXISTS "${_managed_lvgl}")
        message(STATUS "Skipping '${_managed_lvgl}': expected LVGL ${_lvgl_version} sources")
    endif()
endif()

include(FetchContent)

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 QUIET IMPORTED_TARGET sdl2)
endif()
if(TARGET PkgConfig::SDL2)
    set(SLASHVIBE_SDL_TARGET PkgConfig::SDL2)
else()
    find_package(SDL2 CONFIG QUIET)
    if(TARGET SDL2::SDL2)
        set(SLASHVIBE_SDL_TARGET SDL2::SDL2)
    else()
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            SDL2
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG fa24d868ac2f8fd558e4e914c9863411245db8fd
            GIT_SHALLOW FALSE
        )
        FetchContent_MakeAvailable(SDL2)
        if(TARGET SDL2::SDL2-static)
            set(SLASHVIBE_SDL_TARGET SDL2::SDL2-static)
        elseif(TARGET SDL2::SDL2)
            set(SLASHVIBE_SDL_TARGET SDL2::SDL2)
        else()
            message(FATAL_ERROR "Fetched SDL2 did not provide a CMake target")
        endif()
    endif()
endif()

set(LV_CONF_PATH "${CMAKE_CURRENT_LIST_DIR}/lv_conf.h" CACHE STRING "" FORCE)
set(LV_CONF_INCLUDE_SIMPLE ON CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
if(_lvgl_root STREQUAL "")
    # Official LVGL 9.4.0 release commit.
    FetchContent_Declare(
        LVGL
        URL https://codeload.github.com/lvgl/lvgl/tar.gz/c016f72d4c125098287be5e83c0f1abed4706ee5
        URL_HASH SHA256=e3440909b82bd6683fa632323169678181a41ab7b76acb2df1b038ecf90d5894
        BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/lvgl"
    )
    FetchContent_MakeAvailable(LVGL)
    set(_lvgl_root "${lvgl_SOURCE_DIR}")
else()
    add_subdirectory("${_lvgl_root}" "${CMAKE_CURRENT_BINARY_DIR}/lvgl")
endif()
message(STATUS "Using LVGL ${_lvgl_version} sources at '${_lvgl_root}'")
target_link_libraries(lvgl PUBLIC ${SLASHVIBE_SDL_TARGET})
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)

set(_renderer "${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/components/slashvibe_dashboard_lvgl")
include_directories("${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/slashvibe_markdown")
include("${_renderer}/slashvibe_dashboard_lvgl_sources.cmake")
set(_system_ui "${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_ui_runtime")
include("${_system_ui}/views.cmake")
include_directories("${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/include"
                    "${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_input/include"
                    "${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_hostlink/include"
                    "${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_hostlink_tasks/include")
set(_core "${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/components/slashvibe_dashboard_core")

add_library(slashvibe_sim_hostlink_names STATIC
    "${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_hostlink/src/slashvibe_hostlink_types.c"
)

set(_dashboard_domain_sources
    ${_core}/slashvibe_app_state.c
    ${_core}/slashvibe_app_state_metrics.c
    ${_core}/slashvibe_app_state_names.c
    ${_core}/slashvibe_dashboard_action.c
    ${_core}/slashvibe_dashboard_core_presenter.c
    ${_core}/slashvibe_dashboard_render_state.c
    ${_core}/slashvibe_dashboard_state.c
    ${_core}/slashvibe_detail_interaction.c
    ${_core}/slashvibe_plugin_switcher.c
    ${_core}/slashvibe_token_metric_presentation.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_input/src/joystick/joystick_mapping.c
)

add_executable(slashvibe_screen_simulator
    src/main.c
    src/plugin_switcher_sim.c
    src/plugin_switcher_runtime_test.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_input/src/buttons/buttons.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/input/slashvibe_dashboard_input.c
    assets/plugin_previews/slashvibe_sim_plugin_previews.c
    assets/slashvibe_sim_agent_logos.c
    scenarios/slashvibe_sim_scenarios.c
    capture/slashvibe_sim_capture.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/widgets/slashvibe_voice_aurora_runtime.c
    ${SLASHVIBE_DASHBOARD_LVGL_SOURCES}
    ${SV_SYSTEM_VIEW_SOURCES}
    ${_dashboard_domain_sources}
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_geist_regular_20.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_geist_regular_24.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_geist_regular_28.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_space_grotesk_28.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_400_18.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_400_24.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_500_24.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_500_26.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_500_28.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_700_18.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_700_24.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_700_32.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_500_64.c
)
target_include_directories(slashvibe_screen_simulator PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/compat
    ${CMAKE_CURRENT_LIST_DIR}/capture
    ${CMAKE_CURRENT_LIST_DIR}/assets/plugin_previews
    ${CMAKE_CURRENT_LIST_DIR}/scenarios
    ${SLASHVIBE_DASHBOARD_AGENT_ICON_DIR}
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/main
    ${SLASHVIBE_DASHBOARD_LVGL_INCLUDE_DIRS}
    ${_system_ui}/include
    ${_renderer}/internal
    ${_renderer}/motion
    ${_core}/include
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_settings/include
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_mic/include
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/pages
)
target_compile_options(slashvibe_screen_simulator PRIVATE
    -Wall -Wextra -Werror
)
target_compile_definitions(slashvibe_screen_simulator PRIVATE
    SLASHVIBE_SIMULATOR=1
)
target_link_libraries(slashvibe_screen_simulator PRIVATE
    lvgl
    ${SLASHVIBE_SDL_TARGET}
    slashvibe_sim_hostlink_names
)

# Apply exactly the same tile geometry integration as the P4 build.
include("${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/esp_lvgl_adapter/cmake/lvgl_column_tiles.cmake")
slashvibe_lvgl_column_tiles(lvgl "${_lvgl_root}")
# Markdown is the only optional detail surface. Surrounding layout stays main's.
set(_markdown "${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/slashvibe_markdown")
add_library(slashvibe_markdown_parser STATIC ${_markdown}/markdown.c ${_markdown}/memory.c ${_markdown}/md4c_psram.c)
target_include_directories(slashvibe_markdown_parser PUBLIC ${_markdown})
enable_language(ASM)
set(_md_assets_asm "${CMAKE_CURRENT_BINARY_DIR}/markdown_ui_assets.S")
if(APPLE)
    file(WRITE "${_md_assets_asm}" ".section __DATA,__const\n")
else()
    file(WRITE "${_md_assets_asm}" ".section .rodata\n")
endif()
foreach(asset cjk16.bin cjk24.bin cjk26.bin cjk32.bin manifest.txt)
    string(REPLACE "." "_" symbol "${asset}")
    file(APPEND "${_md_assets_asm}" ".globl _binary_slashvibe_ui_${symbol}_start\n_binary_slashvibe_ui_${symbol}_start:\n.incbin \"${SLASHVIBE_SCREEN_SOURCE_ROOT}/assets/ui_pack/${asset}\"\n.globl _binary_slashvibe_ui_${symbol}_end\n_binary_slashvibe_ui_${symbol}_end:\n")
endforeach()
add_library(slashvibe_markdown_existing_cjk STATIC ${_md_assets_asm}
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_ui_runtime/src/fonts/slashvibe_ui_fonts.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/sv_ui_runtime/src/fonts/slashvibe_ui_resource_health.c)
target_include_directories(slashvibe_markdown_existing_cjk PUBLIC ${_system_ui}/include ${SLASHVIBE_SCREEN_SOURCE_ROOT}/main
    PRIVATE ${CMAKE_CURRENT_LIST_DIR}/compat)
target_link_libraries(slashvibe_markdown_existing_cjk PUBLIC lvgl)
file(GLOB _md_latin_fonts CONFIGURE_DEPENDS "${_markdown}/fonts/md_*.c")
add_library(slashvibe_markdown_device_fonts STATIC ${_markdown}/markdown_fonts.c ${_md_latin_fonts}
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/markdown/fonts.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_geist_regular_24.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_geist_medium_24.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/slashvibe_font_geist_medium_28.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/assets/generated/fonts/space_grotesk_700_32.c
    ${SLASHVIBE_SCREEN_SOURCE_ROOT}/assets/fonts/space_grotesk/space_grotesk_700_28.c)
target_include_directories(slashvibe_markdown_device_fonts PUBLIC "${SLASHVIBE_SCREEN_SOURCE_ROOT}/apps/dashboard/markdown")
target_link_libraries(slashvibe_markdown_device_fonts PUBLIC slashvibe_markdown_existing_cjk)
target_sources(slashvibe_screen_simulator PRIVATE markdown/fixtures.c ${_markdown}/markdown_view.c)
target_compile_definitions(slashvibe_screen_simulator PRIVATE SV_DETAIL_MARKDOWN_ENABLE=1 SV_DETAIL_MARKDOWN_SIMULATOR=1)
target_link_libraries(slashvibe_screen_simulator PRIVATE slashvibe_markdown_parser slashvibe_markdown_device_fonts)
include("${SLASHVIBE_SCREEN_SOURCE_ROOT}/components/esp_lvgl_adapter/cmake/lvgl_text_compat.cmake")
sv_md_span_background(lvgl)
sv_lvgl_unicode_spaces(lvgl)
