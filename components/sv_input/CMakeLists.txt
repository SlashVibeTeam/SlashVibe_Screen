idf_component_register(
    SRCS src/events.c src/input_router.c src/input_names.c
         src/buttons/buttons.c src/joystick/joystick.c src/joystick/joystick_mapping.c
    INCLUDE_DIRS include
    PRIV_REQUIRES freertos)
