#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "sv_sound_feedback_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Startup wiring only. Predicates are nonblocking snapshots and never draw UI.
 * Set before starting the worker. A standalone app may omit the platform. */
typedef struct {
    sv_feedback_suppression_t (*suppression)(void);
    bool (*recording_allowed)(uint32_t session, uint32_t binding);
} sv_sound_feedback_platform_t;
esp_err_t sv_sound_feedback_set_platform(const sv_sound_feedback_platform_t *platform);
sv_feedback_suppression_t sv_sound_feedback_suppression_read(void);

typedef enum {
    BOARD_AUDIO_DIAG_BOOT = 0,
    BOARD_AUDIO_DIAG_USB_READY,
    BOARD_AUDIO_DIAG_LCD_BEGIN,
    BOARD_AUDIO_DIAG_LCD_RETURNED,
    BOARD_AUDIO_DIAG_PATTERN_SUBMITTED,
    BOARD_AUDIO_DIAG_ERROR,
} board_audio_diag_code_t;

typedef enum {
    BOARD_AUDIO_DIAG_STARTUP_PRESET_RISE = 0,
    BOARD_AUDIO_DIAG_STARTUP_PRESET_SIGNAL,
    BOARD_AUDIO_DIAG_STARTUP_PRESET_BLOOM,
    BOARD_AUDIO_DIAG_STARTUP_PRESET_COUNT,
} board_audio_diag_startup_preset_t;

void board_audio_diag_force_off(void);
/* Reserve I2S/DMA before UI startup; leaves the amplifier muted. */
esp_err_t board_audio_diag_prepare(void);
esp_err_t board_audio_diag_init_async(void);
bool board_audio_diag_play_async(board_audio_diag_code_t code);
typedef enum {
    SV_SOUND_FEEDBACK_QUEUED,
    SV_SOUND_FEEDBACK_SUPPRESSED,
    SV_SOUND_FEEDBACK_BUSY,
    SV_SOUND_FEEDBACK_UNAVAILABLE,
    SV_SOUND_FEEDBACK_INVALID,
} sv_sound_feedback_result_t;
/* Queued includes coalescing with an identical pending cue. Playback errors are
 * reported by the worker. This call never waits for I2S or a completed sound. */
sv_sound_feedback_result_t sv_sound_feedback_recording_transition(uint32_t session, uint32_t binding, uint32_t round, bool started);
sv_sound_feedback_result_t sv_sound_feedback_request(sv_feedback_cue_t cue);
esp_err_t board_audio_diag_apply_preferences_runtime(bool effects_enabled,
                                                     bool startup_enabled,
                                                     size_t startup_preset);
bool board_audio_diag_enabled(void);
bool board_audio_diag_startup_enabled(void);
size_t board_audio_diag_startup_preset_count(void);
size_t board_audio_diag_startup_preset_get(void);

#ifdef __cplusplus
}
#endif
