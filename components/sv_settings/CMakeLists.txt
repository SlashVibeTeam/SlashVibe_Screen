idf_component_register(
    SRCS src/persistence.c src/slashvibe_settings_service.c src/slashvibe_settings_storage.c
         src/slashvibe_settings_sync.c
    INCLUDE_DIRS include
    REQUIRES sv_input
    PRIV_REQUIRES nvs_flash freertos)
