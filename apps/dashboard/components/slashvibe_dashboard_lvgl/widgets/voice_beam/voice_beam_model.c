/* Wave profile adapted from Beam V87. See design_refs/voice-beam/LICENSE. */
#include "voice_beam_model.h"
#include "voice_beam_tables.h"
#include "voice_beam_intro.h"

#include <assert.h>
#include <string.h>

static const uint8_t bayer[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};

/* R/B occupy 9 bits (0..496), G 10 bits (0..1008). Adding d<=15
 * to all lanes cannot carry into the adjacent lane. Exact old quantization. */
#define BEAM_DITHER_LANES ((1U << 19) | (1U << 9) | 1U)
#define BEAM_TILE_WIDTH 32U
_Static_assert(VOICE_BEAM_WIDTH % BEAM_TILE_WIDTH == 0, "beam width must contain whole tiles");

static uint32_t quantize(voice_beam_rgb_t c)
{
    return (c.r * 31U * 16U / 255U << 19) |
           (c.g * 63U * 16U / 255U << 9) |
           (c.b * 31U * 16U / 255U);
}

static inline uint16_t unpack_rgb565(uint32_t packed, uint32_t dither_lanes)
{
    packed += dither_lanes;
    return (uint16_t)(((packed >> 12) & 0xF800U) |
                      ((packed >> 8) & 0x07E0U) | ((packed >> 4) & 0x001FU));
}

static uint8_t mix(uint8_t a, uint8_t b, unsigned alpha)
{
    return (uint8_t)((a * (255U - alpha) + b * alpha + 127U) / 255U);
}

void voice_beam_model_set_colors(voice_beam_model_t *m,
                                 const voice_beam_rgb_t colors[5],
                                 voice_beam_rgb_t voice, voice_beam_rgb_t background)
{
    assert(m && colors);
    m->voice = voice;
    m->background = background;
    for(unsigned x = 0; x < VOICE_BEAM_WIDTH; ++x) {
        unsigned p = x * 4U * 255U / (VOICE_BEAM_WIDTH - 1U);
        unsigned index = p / 255U;
        if(index == 4) index = 3;
        unsigned alpha = p - index * 255U;
        m->status[x] = (voice_beam_rgb_t){
            mix(colors[index].r, colors[index + 1].r, alpha),
            mix(colors[index].g, colors[index + 1].g, alpha),
            mix(colors[index].b, colors[index + 1].b, alpha)};
    }
    for(unsigned alpha = 0; alpha < 256; ++alpha) {
        voice_beam_rgb_t c = {
            mix(background.r, voice.r, alpha),
            mix(background.g, voice.g, alpha),
            mix(background.b, voice.b, alpha)};
        m->glow_quantized[alpha] = quantize(c);
    }
}

void voice_beam_model_init(voice_beam_model_t *m)
{
    assert(m);
    memset(m, 0, sizeof(*m));
    const voice_beam_rgb_t colors[5] = {
        {114,255,71}, {78,175,255}, {0,255,0}, {255,61,90}, {254,230,42}};
    voice_beam_model_set_colors(m, colors,
                               (voice_beam_rgb_t){114,255,71},
                               (voice_beam_rgb_t){16,16,16});
}

void voice_beam_model_step(voice_beam_model_t *m, uint16_t input, uint32_t dt)
{
    assert(m);
    if(m->phase == VOICE_BEAM_IDLE) return;
    if(dt >= VOICE_BEAM_SETTLE_MS - m->start_ms) m->start_ms = VOICE_BEAM_SETTLE_MS;
    else m->start_ms += dt;
    if(m->start_ms >= VOICE_BEAM_START_MS) m->phase = VOICE_BEAM_LISTENING;
    m->phase_ms = (m->phase_ms + dt % VOICE_BEAM_PERIOD_MS) % VOICE_BEAM_PERIOD_MS;
    /* Match the reference's bounded envelope step after a long UI pause. */
    if(dt > 100U) dt = 100U;
    if(input > 11796U) {
        m->speaking = true;
        m->quiet_ms = 0;
    } else if(input < 6554U) {
        if(m->quiet_ms < 221U) m->quiet_ms += dt;
        if(m->quiet_ms > 220U) m->speaking = false;
    } else {
        m->quiet_ms = 0;
    }
    /* Only the visual scale is enlarged: y = 8x / (1 + 7x). A 20% input corresponds to approximately 67% of the amplitude.
     * The 50% input corresponds to 89% of the full width, while the full width is 100%. The threshold continues to use the original input to avoid
     * The base noise is amplified to trigger the speech; the gain is placed before the envelope, maintaining a smooth rise and fall.
     * Q16: The molecule uses 64 bits to prevent overflow during full matrix multiplication. */
    int32_t target = m->speaking ?
        (int32_t)((uint64_t)8U * input * 65535U / (65535U + 7U * input)) : 0;
    int32_t delta = target - m->level;
    uint32_t coefficient = delta > 0 ? beam_attack[dt] : beam_release[dt];
    /* Signed 64-bit avoids overflowing on full-scale attack. Once per frame. */
    m->level = (uint16_t)(m->level + (int64_t)delta * coefficient / 65535);
    if(target == 0 && m->level < 32U) m->level = 0;
}

void voice_beam_model_reset(voice_beam_model_t *m)
{
    assert(m);
    m->phase = VOICE_BEAM_IDLE;
    m->phase_ms = m->quiet_ms = m->start_ms = m->level = 0;
    m->speaking = false;
}

void voice_beam_model_start(voice_beam_model_t *m)
{
    voice_beam_model_reset(m);
    m->phase = VOICE_BEAM_STARTING;
}

static unsigned position(const voice_beam_model_t *m, unsigned x)
{
    unsigned p = x * 1024U * 256U / VOICE_BEAM_WIDTH;
    unsigned phase = m->phase_ms * 1024U * 256U / VOICE_BEAM_PERIOD_MS;
    return (p + 1024U * 256U - phase) & (1024U * 256U - 1U);
}

static unsigned sample16(const uint16_t *table, unsigned p)
{
    unsigned i = p >> 8, fraction = p & 255U;
    return (table[i] * (256U - fraction) + table[(i + 1) & 1023U] * fraction) >> 8;
}

uint16_t voice_beam_model_height(const voice_beam_model_t *m, unsigned x)
{
    assert(m && x < VOICE_BEAM_WIDTH);
    unsigned p = position(m, x);
    return (uint16_t)(sample16(beam_base, p) +
                      2U * sample16(beam_gain, p) * m->level / 65535U);
}

static uint16_t rgb565_dither(voice_beam_rgb_t c, unsigned d)
{
    /* Stable ordered dithering prevents dark RGB565 glow from banding. */
    unsigned r = (c.r * 31U * 16U / 255U + d) >> 4;
    unsigned g = (c.g * 63U * 16U / 255U + d) >> 4;
    unsigned b = (c.b * 31U * 16U / 255U + d) >> 4;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t rgb565(voice_beam_rgb_t c, unsigned x, unsigned y)
{
    return rgb565_dither(c, bayer[y & 3U][x & 3U]);
}

static inline uint16_t glow_pixel(unsigned up, unsigned reciprocal,
                                  const uint8_t intensity[512], const uint32_t palette[256],
                                  uint32_t dither_lanes)
{
    unsigned fi = up * reciprocal >> 8;
    return unpack_rgb565(palette[fi < 512 ? intensity[fi] : 0], dither_lanes);
}

/* 32-column tiles keep writes contiguous for 64 bytes per row while reducing
 * scratch arrays from 2,912 to 608 bytes. Top rows use the compact palette;
 * the bottom 7 rows keep the exact status-color overlap calculation. */
static void render_listening(const voice_beam_model_t *m, uint16_t *pixels, unsigned first_row)
{
    uint16_t reciprocal[BEAM_TILE_WIDTH];
    uint8_t cover[BEAM_TILE_WIDTH], intensity[512];
    unsigned level = m->level >> 8;
    unsigned crest_opa = 58U + level * 115U / 255U;
    for(unsigned i = 0; i < 512; ++i) intensity[i] = beam_falloff[i] * crest_opa / 255U;
    unsigned last_lit = 511;
    while(last_lit && !intensity[last_lit]) --last_lit;
    for(unsigned tile = 0; tile < VOICE_BEAM_WIDTH; tile += BEAM_TILE_WIDTH) {
        unsigned min_reciprocal = 32768;
        for(unsigned local = 0; local < BEAM_TILE_WIDTH; ++local) {
            unsigned x = tile + local;
            unsigned p = position(m, x), index = p >> 8, f = p & 255U;
            unsigned density = (beam_density[index] * (256U - f) +
                                beam_density[(index + 1) & 1023U] * f) >> 8;
            unsigned height = sample16(beam_base, p) + 2U * sample16(beam_gain, p) * m->level / 65535U;
            reciprocal[local] = (128U * 256U * 256U) / (height > 256U ? height : 256U);
            if(reciprocal[local] < min_reciprocal) min_reciprocal = reciprocal[local];
            cover[local] = density * (80U + level * 175U / 255U) / 255U;
        }
        for(unsigned y = first_row; y < VOICE_BEAM_HEIGHT - 7U; ++y) {
            unsigned up = VOICE_BEAM_HEIGHT - 1U - y;
            uint16_t *row = pixels + y * VOICE_BEAM_WIDTH + tile;
            uint32_t d0 = bayer[y & 3U][0] * BEAM_DITHER_LANES;
            uint32_t d1 = bayer[y & 3U][1] * BEAM_DITHER_LANES;
            uint32_t d2 = bayer[y & 3U][2] * BEAM_DITHER_LANES;
            uint32_t d3 = bayer[y & 3U][3] * BEAM_DITHER_LANES;
            if((up * min_reciprocal >> 8) > last_lit) {
                /* Clear old light even on blank rows; never leave stale peaks. */
                uint32_t background = m->glow_quantized[0];
                uint16_t p0 = unpack_rgb565(background, d0), p1 = unpack_rgb565(background, d1);
                uint16_t p2 = unpack_rgb565(background, d2), p3 = unpack_rgb565(background, d3);
                for(unsigned x = 0; x < BEAM_TILE_WIDTH; x += 4) {
                    row[x] = p0; row[x + 1] = p1;
                    row[x + 2] = p2; row[x + 3] = p3;
                }
            } else {
                for(unsigned x = 0; x < BEAM_TILE_WIDTH; x += 4) {
                    row[x] = glow_pixel(up, reciprocal[x], intensity, m->glow_quantized, d0);
                    row[x + 1] = glow_pixel(up, reciprocal[x + 1], intensity, m->glow_quantized, d1);
                    row[x + 2] = glow_pixel(up, reciprocal[x + 2], intensity, m->glow_quantized, d2);
                    row[x + 3] = glow_pixel(up, reciprocal[x + 3], intensity, m->glow_quantized, d3);
                }
            }
        }
        /* Keep the exact status-color overlap calculation in the bottom 7 rows. */
        for(unsigned y = first_row > VOICE_BEAM_HEIGHT - 7U ? first_row : VOICE_BEAM_HEIGHT - 7U; y < VOICE_BEAM_HEIGHT; ++y) {
            unsigned up = VOICE_BEAM_HEIGHT - 1U - y;
            unsigned status_alpha = up == 0 ? 156U : up == 1 ? 100U : (7U - up) * 7U;
            for(unsigned local = 0; local < BEAM_TILE_WIDTH; ++local) {
                unsigned x = tile + local;
                unsigned fi = up * reciprocal[local] >> 8;
                unsigned alpha = up < 2 ? cover[local] : fi < 512 ? intensity[fi] : 0;
                voice_beam_rgb_t c = {
                    mix(m->background.r, m->status[x].r, status_alpha),
                    mix(m->background.g, m->status[x].g, status_alpha),
                    mix(m->background.b, m->status[x].b, status_alpha)};
                c.r = mix(c.r, m->voice.r, alpha);
                c.g = mix(c.g, m->voice.g, alpha);
                c.b = mix(c.b, m->voice.b, alpha);
                pixels[y * VOICE_BEAM_WIDTH + x] = rgb565(c, x, y);
            }
        }
    }
}

void voice_beam_model_render(const voice_beam_model_t *m, uint16_t *pixels)
{
    voice_beam_model_render_at_origin(m, pixels, 40);
}

void voice_beam_model_render_at_origin(const voice_beam_model_t *m,
                                       uint16_t *pixels, uint16_t origin_x)
{
    voice_beam_model_render_rows(m, pixels, origin_x, 0);
}

/* Conservative light bounds, derived from the existing LUT maxima. Pixels
 * above this row are exactly the dithered background, independent of phase. */
unsigned voice_beam_model_first_row(const voice_beam_model_t *m)
{
    if(m->phase == VOICE_BEAM_IDLE) return VOICE_BEAM_HEIGHT;
    voice_beam_intro_frame_t intro = voice_beam_intro_frame(m->start_ms);
    bool settled = m->phase == VOICE_BEAM_LISTENING;
    if(!settled && !intro.wave_opacity) return VOICE_BEAM_HEIGHT;
    unsigned height = BEAM_MAX_BASE_Q8 + 2U * BEAM_MAX_GAIN_Q8 * m->level / 65535U;
    unsigned reciprocal = (128U * 256U * 256U) / (height > 256U ? height : 256U);
    unsigned crest = 58U + (m->level >> 8) * 115U / 255U;
    unsigned last = 511;
    while(last && !(beam_falloff[last] * crest / 255U)) --last;
    unsigned up = ((last + 1U) * 256U - 1U) / reciprocal;
    if(up < 6) up = 6; /* Status colors occupy the bottom seven rows. */
    return up >= VOICE_BEAM_HEIGHT - 1U ? 0 : VOICE_BEAM_HEIGHT - 1U - up;
}

void voice_beam_model_render_rows(const voice_beam_model_t *m, uint16_t *pixels,
                                  uint16_t origin_x, unsigned first_row)
{
    assert(m && pixels && origin_x < VOICE_BEAM_WIDTH && first_row <= VOICE_BEAM_HEIGHT);
    if(first_row == VOICE_BEAM_HEIGHT) return;
    if(m->phase == VOICE_BEAM_LISTENING && m->start_ms >= VOICE_BEAM_START_MS) {
        render_listening(m, pixels, first_row);
        return;
    }
    const unsigned level = m->level >> 8;
    voice_beam_intro_frame_t intro = voice_beam_intro_frame(m->start_ms);
    bool settled = m->phase == VOICE_BEAM_LISTENING;
    for(unsigned x = 0; x < VOICE_BEAM_WIDTH; ++x) {
        /* Reveal the same moving wave used after expansion. The reveal bounds
         * grow from the marker; they never stretch or restart the waveform. */
        int reveal_x = settled ? (int)x :
            origin_x + ((int)x - origin_x) * 65535 / intro.wave_scale_x_q16;
        bool draw_wave = m->phase != VOICE_BEAM_IDLE && reveal_x >= 0 && reveal_x < VOICE_BEAM_WIDTH;
        unsigned p = position(m, x);
        unsigned index = p >> 8, f = p & 255U;
        unsigned density = (beam_density[index] * (256U - f) +
                            beam_density[(index + 1) & 1023U] * f) >> 8;
        unsigned height = voice_beam_model_height(m, x);
        /* One reciprocal per column; only integer multiply/LUT in the Y loop. */
        unsigned reciprocal = (128U * 256U * 256U) / (height > 256U ? height : 256U);
        unsigned crest_opa = 58U + level * 115U / 255U;
        unsigned cover = density * (80U + level * 175U / 255U) / 255U;
        for(unsigned y = first_row; y < VOICE_BEAM_HEIGHT; ++y) {
            unsigned up = VOICE_BEAM_HEIGHT - 1U - y;
            unsigned fi = up * reciprocal >> 8;
            unsigned alpha = fi < 512 ? beam_falloff[fi] * crest_opa / 255U : 0;
            /* Status stays near the floor. The voice is composited LAST. */
            unsigned status_alpha = up == 0 ? 156U : up == 1 ? 100U :
                                    up < 7 ? (7U - up) * 7U : 0U;
            if(up < 2) alpha = cover;
            if(!settled) {
                unsigned opacity = draw_wave ? intro.wave_opacity : 0;
                alpha = alpha * opacity / 255U;
                status_alpha = status_alpha * opacity / 255U;
            }
            if(!status_alpha) {
                pixels[y * VOICE_BEAM_WIDTH + x] = unpack_rgb565(m->glow_quantized[alpha],
                    bayer[y & 3U][x & 3U] * BEAM_DITHER_LANES);
                continue;
            }
            unsigned color_x = x;
            voice_beam_rgb_t c = {
                mix(m->background.r, m->status[color_x].r, status_alpha),
                mix(m->background.g, m->status[color_x].g, status_alpha),
                mix(m->background.b, m->status[color_x].b, status_alpha)};
            c.r = mix(c.r, m->voice.r, alpha);
            c.g = mix(c.g, m->voice.g, alpha);
            c.b = mix(c.b, m->voice.b, alpha);
            pixels[y * VOICE_BEAM_WIDTH + x] = rgb565(c, x, y);
        }
    }
}
