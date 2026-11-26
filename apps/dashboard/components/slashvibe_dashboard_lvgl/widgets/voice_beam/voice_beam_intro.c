#include "voice_beam_intro.h"
#include "voice_beam_intro_tables.h"

static uint16_t interpolate(uint16_t a, uint16_t b, unsigned t, unsigned duration)
{
    return (uint16_t)(a + ((int32_t)b - a) * (int32_t)t / (int32_t)duration);
}

static unsigned ease(unsigned elapsed, unsigned delay, unsigned duration)
{
    if(elapsed <= delay) return 0;
    if(elapsed - delay >= duration) return 65535;
    unsigned p = (elapsed - delay) * 256U * 256U / duration;
    unsigned i = p >> 8;
    return interpolate(beam_intro_ease[i], beam_intro_ease[i + 1], p & 255U, 256);
}

voice_beam_intro_frame_t voice_beam_intro_frame(uint32_t elapsed)
{
    static const struct { uint16_t ms, y, sx, sy, opacity; } keys[] = {
        {0,   8960, 256, 256, 255}, /* (40, 35), original 20 px status orb */
        {100, 10035,241, 287, 255},
        {212, 13888,200, 353, 242},
        {288, 17920,210, 276, 217},
        {352, 17920,461, 108, 115},
        {400, 17920,717, 36,  0}
    };
    if(elapsed > VOICE_BEAM_SETTLE_MS) elapsed = VOICE_BEAM_SETTLE_MS;
    /* Run the complete reference intro at twice its original speed. */
    elapsed *= 2U;
    unsigned orb_time = elapsed < 400 ? elapsed : 400;
    unsigned i = 0;
    while(i < 4 && orb_time > keys[i + 1].ms) ++i;
    unsigned t = orb_time - keys[i].ms, duration = keys[i + 1].ms - keys[i].ms;
    unsigned wave = ease(elapsed, 270, 750);
    unsigned layer = ease(elapsed, 230, 500);
    return (voice_beam_intro_frame_t){
        .orb_y_q8 = interpolate(keys[i].y, keys[i + 1].y, t, duration),
        .orb_scale_x_q8 = interpolate(keys[i].sx, keys[i + 1].sx, t, duration),
        .orb_scale_y_q8 = interpolate(keys[i].sy, keys[i + 1].sy, t, duration),
        .orb_opacity = (uint8_t)interpolate(keys[i].opacity, keys[i + 1].opacity, t, duration),
        .wave_scale_x_q16 = (uint16_t)(3932U + 61603U * wave / 65535U),
        .wave_scale_y_q16 = (uint16_t)(29491U + 36044U * wave / 65535U),
        .wave_opacity = (uint8_t)((wave * layer / 65535U) * 255U / 65535U),
        /* The reference CSS bloom is approximated by a brief green impact wash. */
        .impact_opacity = (uint8_t)((ease(elapsed, 270, 270) *
                          (65535U - ease(elapsed, 920, 500)) / 65535U) * 200U / 65535U)
    };
}
