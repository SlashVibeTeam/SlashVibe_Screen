# Only compiled when explicitly included in the V6 fast build; this component is not found in regular firmware.
idf_component_register(SRCS audio.c input.c display.c links.c runner.c INCLUDE_DIRS .
    REQUIRES sv_input
    PRIV_REQUIRES sv_mic bsp esp_timer sv_ui_runtime esp_lvgl_adapter lvgl__lvgl heap log sv_hostlink sv_ota debug)
