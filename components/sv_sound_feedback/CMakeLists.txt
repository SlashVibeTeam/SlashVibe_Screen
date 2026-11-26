idf_component_register(
    SRCS src/feedback_player.c src/feedback_tones.c src/feedback_policy.c src/feedback_queue.c
         src/builtin_sounds.c src/preferences.c src/sound_assets.c
    INCLUDE_DIRS include
    PRIV_INCLUDE_DIRS private
    PRIV_REQUIRES bsp sv_settings freertos log nvs_flash esp_partition mbedtls)
