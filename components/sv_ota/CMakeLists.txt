set(ota_sources src/inspect.c src/partition_layout.c src/session/usb_ota_session_runtime.c src/journal/slashvibe_ota_attempt_record.c
                src/health/slashvibe_boot_health_policy.c)
set(ota_private_requires app_update nvs_flash mbedtls spi_flash freertos esp_system log)
if(CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL)
    list(APPEND ota_sources src/health/slashvibe_boot_health.c)
endif()
idf_component_register(SRCS ${ota_sources} INCLUDE_DIRS include PRIV_INCLUDE_DIRS private
                       REQUIRES esp_partition PRIV_REQUIRES ${ota_private_requires})
idf_build_get_property(ota_build_dir BUILD_DIR)
idf_build_get_property(ota_python PYTHON)
set(layout_table "${ota_build_dir}/partition_table/partition-table.bin")
set(layout_generator "${CMAKE_CURRENT_LIST_DIR}/generate_partition_layout.py")
set(layout_header "${CMAKE_CURRENT_BINARY_DIR}/sv_partition_layout_generated.h")
add_custom_command(OUTPUT "${layout_header}"
    COMMAND "${ota_python}" "${layout_generator}" "${layout_table}" "${layout_header}"
    DEPENDS partition_table_bin "${layout_table}" "${layout_generator}"
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${layout_header}")
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
