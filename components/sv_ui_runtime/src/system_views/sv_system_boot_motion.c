#include "sv_system_boot_motion.h"

static uint16_t clamp_permille(uint32_t elapsed_ms, uint32_t duration_ms)
{
    if(duration_ms == 0U || elapsed_ms >= duration_ms) return 1000U;
    return (uint16_t)((elapsed_ms * 1000U) / duration_ms);
}

static uint16_t ease_in_out_cubic(uint16_t progress)
{
    if(progress < 500U) {
        uint32_t value = progress;
        return (uint16_t)((4U * value * value * value) / 1000000U);
    }
    uint32_t inverse = 1000U - progress;
    return (uint16_t)(1000U -
        (4U * inverse * inverse * inverse) / 1000000U);
}

static uint8_t opacity(uint16_t progress)
{
    return (uint8_t)((255U * progress) / 1000U);
}

sv_system_boot_motion_frame_t
sv_system_boot_motion_frame(uint32_t elapsed_ms,
                                    bool reduced_motion,
                                    bool exit_requested,
                                    uint32_t exit_requested_elapsed_ms)
{
    if(reduced_motion) {
        if(exit_requested && elapsed_ms >= exit_requested_elapsed_ms) {
            return (sv_system_boot_motion_frame_t) {
                .phase = SV_SYSTEM_BOOT_MOTION_COMPLETE,
            };
        }
        return (sv_system_boot_motion_frame_t) {
            .phase = SV_SYSTEM_BOOT_MOTION_HOLD,
            .slash_opacity = 255U,
            .wordmark_opacity = 255U,
            .background_opacity = 255U,
        };
    }

    if(elapsed_ms < SV_SYSTEM_BOOT_SLASH_FADE_MS) {
        uint16_t progress = ease_in_out_cubic(clamp_permille(
            elapsed_ms, SV_SYSTEM_BOOT_SLASH_FADE_MS));
        return (sv_system_boot_motion_frame_t) {
            .phase = SV_SYSTEM_BOOT_MOTION_SLASH_FADE_IN,
            .slash_opacity = opacity(progress),
            .background_opacity = 255U,
        };
    }
    if(elapsed_ms < SV_SYSTEM_BOOT_INTRO_MS) {
        uint16_t progress = ease_in_out_cubic(clamp_permille(
            elapsed_ms - SV_SYSTEM_BOOT_SLASH_FADE_MS,
            SV_SYSTEM_BOOT_WORDMARK_FADE_MS));
        return (sv_system_boot_motion_frame_t) {
            .phase = SV_SYSTEM_BOOT_MOTION_WORDMARK_FADE_IN,
            .slash_opacity = 255U,
            .wordmark_opacity = opacity(progress),
            .background_opacity = 255U,
        };
    }

    uint32_t exit_start_ms = exit_requested_elapsed_ms;
    if(exit_start_ms < SV_SYSTEM_BOOT_INTRO_MS) {
        exit_start_ms = SV_SYSTEM_BOOT_INTRO_MS;
    }

    if(exit_requested && elapsed_ms >= exit_start_ms) {
        uint32_t exit_elapsed_ms = elapsed_ms - exit_start_ms;
        if(exit_elapsed_ms < SV_SYSTEM_BOOT_BRAND_FADE_OUT_MS) {
            uint16_t progress = ease_in_out_cubic(clamp_permille(
                exit_elapsed_ms, SV_SYSTEM_BOOT_BRAND_FADE_OUT_MS));
            uint8_t brand_opacity = opacity((uint16_t)(1000U - progress));
            return (sv_system_boot_motion_frame_t) {
                .phase = SV_SYSTEM_BOOT_MOTION_BRAND_FADE_OUT,
                .slash_opacity = brand_opacity,
                .wordmark_opacity = brand_opacity,
                .background_opacity = 255U,
            };
        }
        uint32_t ui_elapsed_ms =
            exit_elapsed_ms - SV_SYSTEM_BOOT_BRAND_FADE_OUT_MS;
        if(ui_elapsed_ms < SV_SYSTEM_BOOT_UI_FADE_IN_MS) {
            uint16_t progress = ease_in_out_cubic(clamp_permille(
                ui_elapsed_ms, SV_SYSTEM_BOOT_UI_FADE_IN_MS));
            return (sv_system_boot_motion_frame_t) {
                .phase = SV_SYSTEM_BOOT_MOTION_UI_FADE_IN,
                .background_opacity =
                    opacity((uint16_t)(1000U - progress)),
            };
        }
        return (sv_system_boot_motion_frame_t) {
            .phase = SV_SYSTEM_BOOT_MOTION_COMPLETE,
        };
    }
    return (sv_system_boot_motion_frame_t) {
        .phase = SV_SYSTEM_BOOT_MOTION_HOLD,
        .slash_opacity = 255U,
        .wordmark_opacity = 255U,
        .background_opacity = 255U,
    };
}
