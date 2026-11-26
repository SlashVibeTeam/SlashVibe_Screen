#ifndef VOICE_BEAM_INTRO_H
#define VOICE_BEAM_INTRO_H
#include <stdint.h>

#define VOICE_BEAM_START_MS 510U
#define VOICE_BEAM_SETTLE_MS 710U

/* V87 detailRecordStart at 2x: 200 ms orb, 115/135 ms delayed reveal. */
typedef struct {
    uint16_t orb_y_q8;
    uint16_t orb_scale_x_q8;
    uint16_t orb_scale_y_q8;
    uint8_t orb_opacity;
    uint16_t wave_scale_x_q16;
    uint16_t wave_scale_y_q16;
    uint8_t wave_opacity;
    uint8_t impact_opacity;
} voice_beam_intro_frame_t;

voice_beam_intro_frame_t voice_beam_intro_frame(uint32_t elapsed_ms);
#endif
