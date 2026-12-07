idf_component_register(
    SRCS src/feedback_player.c src/feedback_tones.c src/feedback_policy.c src/feedback_queue.c
         src/builtin_sounds.c src/preferences.c
    INCLUDE_DIRS include
    PRIV_INCLUDE_DIRS private
    PRIV_REQUIRES bsp sv_settings freertos log)

set(sound_source_dir "${CMAKE_CURRENT_LIST_DIR}/assets")
file(GLOB optional_sounds CONFIGURE_DEPENDS
    "${sound_source_dir}/startup.pcm" "${sound_source_dir}/attention.pcm"
    "${sound_source_dir}/ready.pcm" "${sound_source_dir}/error.pcm")
foreach(sound IN LISTS optional_sounds)
    get_filename_component(cue "${sound}" NAME_WE)
    file(SIZE "${sound}" size)
    math(EXPR remainder "${size} % 2")
    set(max_size 192000)
    if(cue STREQUAL "startup")
        set(max_size 320000)
    endif()
    if(size EQUAL 0 OR size GREATER max_size OR NOT remainder EQUAL 0)
        message(FATAL_ERROR "${sound} must contain 32 kHz mono PCM16 within ${max_size} bytes")
    endif()
    string(TOUPPER "${cue}" cue_macro)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE "SV_BUILTIN_PCM_${cue_macro}=1")
    target_add_binary_data(${COMPONENT_LIB} "${sound}" BINARY RENAME_TO "slashvibe_feedback_${cue}.pcm")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sound}")
endforeach()
