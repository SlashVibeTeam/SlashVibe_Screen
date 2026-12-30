#include "uac_speaker.h"
#include "uac_speaker_session.h"
#include "uac_speaker_batch.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>

static bool s_current = true;
static bool s_ready;
static bool s_expire_during_init;
static unsigned s_begins, s_aborts, s_failures, s_prepares, s_writes;
static esp_err_t s_prepare_result;
static const int16_t s_pcm[] = {1, 2, 3, 4};

static bool current(void)
{
    return s_current;
}

esp_err_t sv_speaker_status(sv_speaker_status_t *status)
{
    *status = (sv_speaker_status_t){.ready = s_ready};
    return ESP_OK;
}

esp_err_t sv_speaker_init(void)
{
    ++s_prepares;
    s_ready = s_prepare_result == ESP_OK;
    s_current = !s_expire_during_init;
    return s_prepare_result;
}

esp_err_t sv_speaker_begin(const sv_speaker_format_t *format, uint32_t timeout,
                           sv_speaker_session_t *session)
{
    ++s_begins;
    assert(format->channels == 1 && format->rate_hz == 48000);
    if (!s_ready) {
        assert(timeout == 48);
        return ESP_ERR_INVALID_SIZE;
    }
    assert(timeout == 0);
    *session = 42;
    return ESP_OK;
}

esp_err_t sv_speaker_abort(sv_speaker_session_t session)
{
    assert(session == 42);
    ++s_aborts;
    return s_aborts <= s_failures ? ESP_ERR_INVALID_STATE : ESP_OK;
}

static esp_err_t release(void *ctx)
{
    return sv_uac_speaker_close(ctx);
}

esp_err_t sv_speaker_write_observed(sv_speaker_session_t session, const int16_t *pcm,
                                    size_t frames, uint32_t timeout, size_t *accepted,
                                    sv_speaker_write_diag_t *diag)
{
    assert(session == 42);
    *diag = (sv_speaker_write_diag_t){0};
    *accepted = 2;
    if (++s_writes == 1) {
        assert(pcm == s_pcm && frames == 4 && timeout == 48);
        return ESP_ERR_TIMEOUT;
    }
    assert(pcm == s_pcm + 2 && frames == 2 && timeout == 24);
    return ESP_OK;
}

static void controls(void)
{
    int8_t mute[2] = {1, 0};
    assert(uac_speaker_mute(mute));
    mute[1] = 1;
    mute[0] = 0;
    assert(uac_speaker_mute(mute));
    mute[1] = 0;
    assert(!uac_speaker_mute(mute));
    assert(uac_speaker_gain_q15(0, 0) == 32768);
    assert(uac_speaker_gain_q15(-10 * 256, -10 * 256) == 3277);
    assert(uac_speaker_gain_q15(-50 * 256, 0) == 104);
    assert(uac_speaker_gain_q15(INT16_MIN, 0) == 0);
    assert(uac_speaker_gain_q15(0, INT16_MIN) == 0);
    for (int value = INT16_MIN; value <= INT16_MAX; ++value) {
        const bool valid = value == INT16_MIN ||
            (value >= -12800 && value <= 0 && value % 256 == 0);
        assert(uac_speaker_volume_valid(value) == valid);
        uint16_t gain = uac_speaker_gain_q15(value, 0);
        assert(gain <= 32768 && (valid || !gain));
        assert(gain == uac_speaker_gain_q15(0, value));
    }
}

int main(void)
{
    controls();
    sv_uac_speaker_session_t owner = {0};
    assert(sv_uac_speaker_open(&owner, 48000, current) == ESP_OK);
    assert(s_prepares == 1 && s_begins == 2 && owner.session == 42);
    sv_uac_batch_result_t batch;
    assert(sv_uac_write_batch(owner.session, s_pcm, 4, current, &batch) == ESP_OK);
    assert(batch.written == 4 && batch.recovered == 2 && s_writes == 2);

    uac_speaker_route_t route = {.generation = 10, .playing = true};
    s_failures = 2;
    assert(!uac_speaker_route_ready(&route, 10, true, release, &owner));
    assert(!uac_speaker_route_ready(&route, 10, false, release, &owner));
    assert(owner.session == 42);
    assert(uac_speaker_route_ready(&route, 10, false, release, &owner));
    assert(uac_speaker_route_ready(&route, 10, true, release, &owner));
    assert(!owner.session && s_aborts == 3);

    route.playing = true;
    owner.session = 42;
    s_failures = 6;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        assert(!uac_speaker_route_ready(&route, 11, false, release, &owner));
    }
    assert(s_aborts == 6 && owner.session == 42);
    assert(uac_speaker_route_ready(&route, 12, false, release, &owner));
    assert(!owner.session && s_aborts == 7);

    s_ready = false;
    s_prepare_result = ESP_ERR_NO_MEM;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        assert(sv_uac_speaker_open(&owner, 48000, current) != ESP_OK);
    }
    assert(s_prepares == 2 && !owner.session);
    assert(release(&owner) == ESP_OK);
    s_prepare_result = ESP_OK;
    s_expire_during_init = true;
    assert(sv_uac_speaker_open(&owner, 48000, current) == ESP_ERR_INVALID_STATE);
    assert(s_prepares == 3 && !owner.session);
    puts("PASS speaker controls, close retry, generation isolation, recovery and partial write");
}
