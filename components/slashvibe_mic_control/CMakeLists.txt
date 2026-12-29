set(SLASHVIBE_MIC_CONTROL_SRCS
    slashvibe_ac710_power.c
    sv_ac710_aux.c
    slashvibe_mic_hall.c
    slashvibe_mic_audio.c
    slashvibe_mic_control_state.c
    slashvibe_mic_control_protocol.c
    slashvibe_mic_uart_tx.c
    slashvibe_mic_control_wire.c)

idf_component_register(
    SRCS ${SLASHVIBE_MIC_CONTROL_SRCS}
    INCLUDE_DIRS include
    REQUIRES slashvibe_wire esp_common sv_input)
