#include "uac_pcm_reader.h"
#include "pcm_pool.h"
#include "slashvibe_mic_control_runtime.h"
#include "esp_timer.h"

#include <assert.h>
#include <stdio.h>

static int64_t s_now;
static uint32_t s_delays[8], s_waits[8], s_takes;
static sv_mic_pcm_frame_t s_frames[8];
static bool s_ready = true, s_audio = true;
static unsigned s_retries, s_gaps, s_zeros, s_underflows, s_returns;
static unsigned s_preroll_discards;
static bool s_close_busy;
static bool s_packet_rejected;
static sv_uac_pcm_reader_t s_reader;
static int16_t s_pcm[480];

bool sv_input_event_is_valid(const sv_input_event_t *event) { return event != NULL; }
int64_t esp_timer_get_time(void) { return s_now; }
bool slashvibe_mic_control_runtime_is_ready(void) { return s_ready; }
void slashvibe_mic_control_note_uac_underflow(void) { ++s_underflows; }
void slashvibe_mic_control_note_uac_discontinuity(void) { ++s_gaps; }
void slashvibe_mic_control_note_uac_zero_samples(size_t n) { s_zeros += n; }
void slashvibe_mic_control_audio_packet_end(void) {}

esp_err_t slashvibe_mic_control_audio_start(void)
{
    s_audio = ++s_retries > 1;
    return s_audio ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t sv_mic_pcm_open(sv_mic_pcm_owner_t owner, sv_mic_pcm_session_t *session)
{
    assert(owner == SV_MIC_PCM_USB);
    if (!s_ready || !s_audio) {
        return ESP_ERR_INVALID_STATE;
    }
    *session = 1;
    return ESP_OK;
}

esp_err_t sv_mic_pcm_close(sv_mic_pcm_session_t session)
{
    assert(session == 1);
    return s_close_busy ? ESP_ERR_INVALID_STATE : ESP_OK;
}

void sv_mic_pcm_pool_discard_preroll(void)
{
    assert(s_reader.session);
    ++s_preroll_discards;
}

esp_err_t sv_mic_pcm_take(sv_mic_pcm_session_t session, uint32_t wait, sv_mic_pcm_borrow_t *out)
{
    const unsigned i = s_takes++;
    assert(session == 1 && i < 8);
    s_waits[i] = wait;
    if (s_delays[i] > wait * 1000) {
        s_now += wait * 1000;
        return ESP_ERR_TIMEOUT;
    }
    s_now += s_delays[i];
    *out = (sv_mic_pcm_borrow_t){.frame = &s_frames[i], .borrow_id = i + 1};
    return ESP_OK;
}

esp_err_t sv_mic_pcm_return(sv_mic_pcm_session_t session, sv_mic_pcm_borrow_t borrow)
{
    assert(session == 1 && borrow.frame == &s_frames[borrow.borrow_id - 1]);
    ++s_returns;
    return ESP_OK;
}

bool slashvibe_mic_control_audio_frame_is_current(const sv_mic_pcm_frame_t *frame)
{
    return frame->route_generation == 1;
}

bool slashvibe_mic_control_audio_packet_begin(const slashvibe_mic_audio_binding_t *binding,
                                             uint32_t timeout_ms)
{
    assert(timeout_ms <= 1);
    return !s_packet_rejected && binding->locked && binding->route_generation == 1;
}

static void reset(void)
{
    assert(sv_uac_pcm_close(&s_reader, false) == ESP_OK);
    s_takes = s_returns = s_gaps = s_underflows = s_zeros = 0;
    for (unsigned i = 0; i < 8; ++i) {
        s_delays[i] = 5000;
        s_frames[i] = (sv_mic_pcm_frame_t){
            .frame_sequence = i + 1, .connection_epoch = 1, .route_revision = 1,
            .route_generation = 1,
        };
        for (unsigned n = 0; n < SV_MIC_PCM_SAMPLES_PER_FRAME; ++n) {
            s_frames[i].samples[n] = i + 1;
        }
    }
}

static void read_samples(size_t count)
{
    size_t bytes = 0;
    assert(sv_uac_pcm_read(&s_reader, (uint8_t *)s_pcm, count * 2, &bytes, false) == ESP_OK);
    assert(bytes == count * 2);
}

int main(void)
{
    reset();
    s_frames[0].flags = 1;
    s_frames[0].frame_sequence = UINT32_MAX;
    s_frames[1].frame_sequence = 1;
    read_samples(320);
    assert(s_waits[0] == 15 && s_waits[1] == 10 && !s_gaps && !s_zeros);
    assert(s_pcm[159] == 1 && s_pcm[160] == 2 && s_returns == 2);

    reset();
    s_delays[0] = 10500;
    s_delays[1] = 6000;
    read_samples(320);
    assert(s_waits[1] == 5 && s_underflows == 1 && s_zeros == 160);
    assert(s_pcm[159] == 1 && s_pcm[160] == 0 && s_pcm[319] == 0);

    reset();
    s_delays[0] = 15000;
    s_delays[1] = 0;
    read_samples(480);
    assert(!s_waits[1] && !s_waits[2] && s_returns == 2);
    assert(s_pcm[319] == 2 && s_pcm[320] == 0 && s_zeros == 160 && s_underflows == 1);

    reset();
    s_frames[1].flags = 1;
    read_samples(64);
    read_samples(160);
    assert(s_pcm[95] == 1 && s_pcm[96] == 0 && s_gaps == 1 && s_zeros == 64);
    read_samples(160);
    assert(s_pcm[0] == 2 && s_pcm[159] == 2 && s_gaps == 1 && s_returns == 2);
    s_frames[2].frame_sequence = 5;
    read_samples(80);
    assert(s_pcm[0] == 3 && s_gaps == 2);
    assert(sv_uac_pcm_close(&s_reader, false) == ESP_OK && s_returns == 3);

    reset();
    s_frames[1].route_generation = 2;
    read_samples(320);
    assert(s_zeros == 320 && s_gaps == 1 && s_returns == 2);
    assert(s_pcm[0] == 0 && s_pcm[319] == 0);

    /* Valid frames from different connections require silence. Retain the new frame for the next batch. */
    reset();
    s_frames[1].connection_epoch = 2;
    read_samples(320);
    assert(s_zeros == 320 && s_gaps == 1 && s_returns == 1 && s_takes == 2);
    assert(s_pcm[0] == 0 && s_pcm[319] == 0);
    read_samples(160);
    assert(s_takes == 2 && s_returns == 2 && s_pcm[0] == 2 && s_pcm[159] == 2);

    /* A route change at delivery invalidates the entire batch, including the assembled prefix. */
    reset();
    s_packet_rejected = true;
    read_samples(320);
    s_packet_rejected = false;
    assert(s_zeros == 320 && s_gaps == 1 && s_returns == 2 && !s_underflows);
    assert(s_pcm[0] == 0 && s_pcm[319] == 0);

    reset();
    read_samples(64);
    assert(!s_preroll_discards && s_reader.borrow.frame);
    size_t bytes = 0;
    s_close_busy = true;
    assert(sv_uac_pcm_read(&s_reader, (uint8_t *)s_pcm, 640, &bytes, true) == ESP_ERR_INVALID_STATE);
    assert(!bytes && s_reader.session && !s_reader.borrow.frame);
    s_close_busy = false;
    for (unsigned i = 0; i < 2; ++i) {
        assert(sv_uac_pcm_read(&s_reader, (uint8_t *)s_pcm, 640, &bytes, true) == ESP_OK);
        assert(bytes == 640 && !s_reader.session && s_pcm[0] == 0 && s_pcm[319] == 0);
    }
    assert(s_zeros == 640 && !s_underflows && s_returns == 1 && s_takes == 1);
    read_samples(320);
    read_samples(320);
    assert(s_preroll_discards == 1 && !s_reader.resume_live && s_pcm[319] == 5);

    /* A fresh Alt 1 after a USB reset during maintenance keeps its own preroll. */
    reset();
    assert(sv_uac_pcm_read(&s_reader, (uint8_t *)s_pcm, 640, &bytes, true) == ESP_OK);
    assert(s_reader.resume_live && !s_reader.session);
    assert(sv_uac_pcm_close(&s_reader, false) == ESP_OK);
    read_samples(320);
    assert(s_preroll_discards == 1 && !s_reader.resume_live && s_pcm[319] == 2);

    reset();
    s_ready = s_audio = false;
    read_samples(320);
    assert(!s_retries && s_zeros == 320);
    s_ready = true;
    bytes = 17;
    assert(sv_uac_pcm_read(&s_reader, (uint8_t *)s_pcm, 640, &bytes, false) == ESP_ERR_NO_MEM);
    assert(!bytes && s_retries == 1);
    assert(sv_uac_pcm_read(&s_reader, (uint8_t *)s_pcm, 640, &bytes, false) == ESP_ERR_INVALID_STATE);
    assert(!bytes && s_retries == 1);
    s_now += 1000000;
    read_samples(320);
    assert(s_retries == 2 && s_returns == 2 && s_pcm[319] == 2);
    puts("PCM reader deadline, continuity, maintenance, stale route and retry passed");
}
