file(GLOB markdown_latin_fonts "fonts/md_*.c")
idf_component_register(SRCS "markdown.c" "memory.c" "md4c_psram.c" "markdown_view.c"
    "markdown_fonts.c" ${markdown_latin_fonts}
    INCLUDE_DIRS "." REQUIRES lvgl__lvgl heap)

# Rendering support is installed with this component, including standalone users.
include("${CMAKE_CURRENT_LIST_DIR}/../esp_lvgl_adapter/cmake/lvgl_text_compat.cmake")
idf_component_get_property(markdown_lvgl lvgl__lvgl COMPONENT_LIB)
sv_md_span_background(${markdown_lvgl})
sv_lvgl_unicode_spaces(${markdown_lvgl})
