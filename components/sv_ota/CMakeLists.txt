set(ota_sources src/inspect.c src/session/usb_ota_session_runtime.c src/journal/slashvibe_ota_attempt_record.c
                src/health/slashvibe_boot_health_policy.c)
set(ota_private_requires app_update nvs_flash mbedtls spi_flash freertos esp_system log)
if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL)
    list(APPEND ota_sources src/health/slashvibe_boot_health.c)
endif()
if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL AND NOT CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED)
    list(APPEND ota_sources
        src/assets/slashvibe_ui_asset_pack.c
        src/assets/slashvibe_ui_asset_writer.c
        src/assets/slashvibe_ui_asset_metadata.c
        src/assets/slashvibe_ui_asset_boot.c
        src/assets/usb_ui_assets_ota.c)
endif()
idf_component_register(SRCS ${ota_sources} INCLUDE_DIRS include PRIV_INCLUDE_DIRS private
                       REQUIRES esp_partition PRIV_REQUIRES ${ota_private_requires})
if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL AND NOT CONFIG_SLASHVIBE_UI_ASSETS_EMBEDDED)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLASHVIBE_UI_ASSET_OTA=1)
endif()
