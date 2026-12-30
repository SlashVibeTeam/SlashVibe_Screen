#include "slashvibe_hostlink_command.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned s_emitted;
static enum { LEGACY, CURRENT, MAXIMUM, UNAVAILABLE } s_case;

static bool read_uac(sv_uac_diagnostics_t *out)
{
    if (s_case == UNAVAILABLE) {
        return false;
    }
    const bool max = s_case == MAXIMUM;
    out->streaming = max;
    out->frames = max ? UINT32_MAX : 1;
    out->underflows = max ? UINT32_MAX : 2;
    out->discontinuities = max ? UINT32_MAX : 3;
    out->mic_queued_empty = max ? UINT32_MAX : 4;
    out->mic_rejected = max ? UINT32_MAX : 5;
    out->mic_complete_empty = max ? UINT32_MAX : 6;
    out->mic_failed = max ? UINT32_MAX : 7;
    out->mic_data_packets = max ? UINT32_MAX : 8;
    if (s_case != LEGACY) {
        out->i2s_rx_queue_overflows = max ? UINT32_MAX : 9;
        out->mic_zero_samples = max ? UINT32_MAX : 10;
        out->mic_short_reads = max ? UINT32_MAX : 11;
        out->spk_failed = max ? UINT32_MAX : 12;
        out->spk_empty = max ? UINT32_MAX : 13;
        out->spk_rearm_failed = max ? UINT32_MAX : 14;
        out->spk_overwritten_frames = max ? UINT32_MAX : 15;
        out->spk_expand = max ? UINT32_MAX : 16;
        out->spk_shrink = max ? UINT32_MAX : 17;
        out->mic_muted = true;
    }
    return true;
}

static void emit(const char *line, void *expected)
{
    ++s_emitted;
    assert(strcmp(line, expected) == 0);
    if (s_case == MAXIMUM) {
        printf("AUDIO_DIAGNOSTICS maximum line: %zu bytes\n", strlen(line));
    }
}

int main(void)
{
    const slashvibe_hostlink_command_io_t io = {.emit = emit};
    const slashvibe_hostlink_command_ops_t ops = {.read_uac = read_uac};
    static const char *const expected[] = {
        [LEGACY] = "SVDBG:HOSTLINK AUDIO_DIAGNOSTICS streaming=0 i2s_frames=1 underflows=2"
                   " discontinuities=3 mic_queued_empty=4 mic_rejected=5 mic_complete_empty=6"
                   " mic_failed=7 mic_data_packets=8 i2s_rx_queue_overflows=0 mic_zero_samples=0"
                   " mic_short_reads=0 spk_failed=0 spk_empty=0 spk_rearm_failed=0"
                   " spk_overwritten_frames=0"
                   " spk_expand=0 spk_shrink=0 mic_muted=0",
        [CURRENT] = "SVDBG:HOSTLINK AUDIO_DIAGNOSTICS streaming=0 i2s_frames=1 underflows=2"
                    " discontinuities=3 mic_queued_empty=4 mic_rejected=5 mic_complete_empty=6"
                    " mic_failed=7 mic_data_packets=8 i2s_rx_queue_overflows=9 mic_zero_samples=10"
                    " mic_short_reads=11 spk_failed=12 spk_empty=13 spk_rearm_failed=14"
                    " spk_overwritten_frames=15"
                    " spk_expand=16 spk_shrink=17 mic_muted=1",
        [MAXIMUM] = "SVDBG:HOSTLINK AUDIO_DIAGNOSTICS streaming=1 i2s_frames=4294967295"
                    " underflows=4294967295 discontinuities=4294967295 mic_queued_empty=4294967295"
                    " mic_rejected=4294967295 mic_complete_empty=4294967295 mic_failed=4294967295"
                    " mic_data_packets=4294967295 i2s_rx_queue_overflows=4294967295"
                    " mic_zero_samples=4294967295 mic_short_reads=4294967295 spk_failed=4294967295"
                    " spk_empty=4294967295 spk_rearm_failed=4294967295 spk_overwritten_frames=4294967295"
                    " spk_expand=4294967295 spk_shrink=4294967295 mic_muted=1",
        [UNAVAILABLE] = "SVDBG:HOSTLINK AUDIO_DIAGNOSTICS unavailable",
    };
    for (s_case = LEGACY; s_case <= UNAVAILABLE; ++s_case) {
        s_emitted = 0;
        esp_err_t result = slashvibe_hostlink_command_handle(
            "AUDIO_DIAGNOSTICS", &io, &ops, (void *)expected[s_case]);
        assert(result == (s_case == UNAVAILABLE ? ESP_ERR_INVALID_STATE : ESP_OK));
        assert(s_emitted == 1);
    }
    puts("AUDIO_DIAGNOSTICS legacy, current, maximum and unavailable passed");
}
