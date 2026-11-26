#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_SYSTEM_BOOT_WORDMARK_W = 269,
    SV_SYSTEM_BOOT_WORDMARK_H = 44,
    SV_SYSTEM_BOOT_SLASH_FADE_MS = 600,
    SV_SYSTEM_BOOT_WORDMARK_FADE_MS = 800,
    SV_SYSTEM_BOOT_BRAND_FADE_OUT_MS = 300,
    SV_SYSTEM_BOOT_UI_FADE_IN_MS = 300,
    SV_SYSTEM_BOOT_INTRO_MS =
        SV_SYSTEM_BOOT_SLASH_FADE_MS +
        SV_SYSTEM_BOOT_WORDMARK_FADE_MS,
};

typedef enum {
    SV_SYSTEM_BOOT_MOTION_SLASH_FADE_IN = 0,
    SV_SYSTEM_BOOT_MOTION_WORDMARK_FADE_IN,
    SV_SYSTEM_BOOT_MOTION_HOLD,
    SV_SYSTEM_BOOT_MOTION_BRAND_FADE_OUT,
    SV_SYSTEM_BOOT_MOTION_UI_FADE_IN,
    SV_SYSTEM_BOOT_MOTION_COMPLETE,
} sv_system_boot_motion_phase_t;

typedef struct {
    sv_system_boot_motion_phase_t phase;
    uint8_t slash_opacity;
    uint8_t wordmark_opacity;
    uint8_t background_opacity;
} sv_system_boot_motion_frame_t;

sv_system_boot_motion_frame_t
sv_system_boot_motion_frame(uint32_t elapsed_ms,
                                    bool reduced_motion,
                                    bool exit_requested,
                                    uint32_t exit_requested_elapsed_ms);

#ifdef __cplusplus
}
#endif
