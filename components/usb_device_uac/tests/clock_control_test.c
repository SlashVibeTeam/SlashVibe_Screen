#include "uac_clock_control.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { PERIOD = 192 };

static void check_pcm(int skew)
{
    int16_t pcm[PERIOD + 1];
    int16_t original[PERIOD + 1];
    for (int i = 0; i <= PERIOD; ++i) {
        original[i] = i % 2 == 0 ? INT16_MIN : INT16_MAX;
    }
    memcpy(pcm, original, sizeof(pcm));
    uac_speaker_interpolate(pcm, PERIOD, skew);
    for (int i = 1; i < PERIOD; ++i) {
        const int expected = ((PERIOD - 1 - i) * original[i] +
                              i * original[i + skew]) / (PERIOD - 1);
        assert(pcm[i] == expected);
    }
    assert(pcm[0] == original[0] && pcm[PERIOD - 1] == original[PERIOD - 1 + skew]);
    assert(pcm[PERIOD] == original[PERIOD]);
    memset(pcm, 0, sizeof(pcm));
    uac_speaker_interpolate(pcm, PERIOD, skew);
    for (int i = 0; i < PERIOD; ++i) {
        assert(pcm[i] == 0);
    }
}

/* Fixed host rate, 1 ms packets. One I2S completion releases one period.
 * A worker waiting for USB leaves that completion queued (IDF depth 3). */
static void run_clock(unsigned hz, int ppm, bool adaptive)
{
    uac_speaker_clock_t clock = {0};
    unsigned pending = 0, ready = 0, peak = 0, lost = 0;
    unsigned expanded = 0, shrunk = 0, packets = 0;
    uint64_t dma = 0;
    bool started = false;
    for (unsigned ms = 0; ms < 1800000; ++ms) {
        packets += hz;
        ready += packets / 1000;
        packets %= 1000;
        if (!started && ready >= 2 * PERIOD) {
            started = true;
            ready -= PERIOD; /* first write is waiting for the DMA */
            continue;
        }
        if (!started) {
            continue;
        }
        dma += (uint64_t)hz * (1000000 + ppm);
        if (dma >= PERIOD * 1000000000ULL) {
            dma -= PERIOD * 1000000000ULL;
            if (pending == 3) {
                ++lost;
            } else {
                ++pending;
            }
        }
        while (pending && ready >= PERIOD) {
            const int skew = adaptive ? uac_speaker_adjust(&clock, ready, PERIOD) : 0;
            assert((int)ready >= PERIOD + skew);
            ready -= PERIOD + skew;
            expanded += skew < 0;
            shrunk += skew > 0;
            --pending;
        }
        if (ready > peak) {
            peak = ready;
        }
    }
    printf("speaker %u Hz %+d ppm adaptive=%d: lost=%u peak=%u expand=%u shrink=%u\n",
           hz, ppm, adaptive, lost, peak, expanded, shrunk);
    if (!adaptive) {
        assert(lost > 0);
    } else {
        assert(lost == 0 && peak < 3 * PERIOD);
        assert((expanded > 0) == (ppm > 0));
        assert((shrunk > 0) == (ppm < 0));
    }
}

int main(void)
{
    check_pcm(-1);
    check_pcm(1);
    uac_speaker_clock_t clock = {0};
    for (int i = 0; i < 100; ++i) {
        assert(uac_speaker_adjust(&clock, i % 2 ? PERIOD : PERIOD * 3, PERIOD) == 0);
    }
    run_clock(48000, 30, false);
    const int offsets[] = {-150, -30, 0, 30, 150};
    for (int i = 0; i < 5; ++i) {
        run_clock(48000, offsets[i], true);
        run_clock(44100, offsets[i], true);
    }
}
