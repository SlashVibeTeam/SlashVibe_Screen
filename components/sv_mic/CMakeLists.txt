set(mic_runtime src/device/slashvibe_mic_control_runtime_stub.c)
if(CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE)
    set(mic_runtime src/device/slashvibe_mic_control_runtime.c)
    if(CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL)
        list(APPEND mic_runtime src/audio/i2s_window.c)
    endif()
    if(CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL AND CONFIG_SLASHVIBE_MIC_AC710_COMPAT)
        list(APPEND mic_runtime src/device/v7_link.c)
    endif()
endif()
idf_component_register(
    SRCS ${mic_runtime} src/pairing/slashvibe_ac710_pair.c src/pairing/slashvibe_ac710_pair_runtime.c src/device/slashvibe_mic_control_input_gate.c src/device/mic_status.c
         src/power/mic_power.c src/hall/mic_hall.c src/audio/mic_audio.c src/audio/pcm_session.c src/audio/usb_input.c src/audio/uac_pcm_reader.c src/audio/uac_speaker_batch.c
    INCLUDE_DIRS include
    PRIV_INCLUDE_DIRS private
    REQUIRES slashvibe_mic_control
    PRIV_REQUIRES bsp usb_device_uac esp_timer esp_app_format esp_hw_support freertos)
