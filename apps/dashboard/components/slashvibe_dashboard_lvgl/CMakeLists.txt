include("${CMAKE_CURRENT_LIST_DIR}/slashvibe_dashboard_lvgl_sources.cmake")

idf_component_register(
    SRCS ${SLASHVIBE_DASHBOARD_LVGL_SOURCES}
    INCLUDE_DIRS ${SLASHVIBE_DASHBOARD_LVGL_INCLUDE_DIRS}
    PRIV_INCLUDE_DIRS "${SLASHVIBE_DASHBOARD_AGENT_ICON_DIR}"
    REQUIRES sv_ui_runtime slashvibe_markdown lvgl__lvgl slashvibe_dashboard_core
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE SV_DETAIL_MARKDOWN_ENABLE=1)
