#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "tusb.h"
#include "uac_clock_control.h"
#include "device/usbd_pvt.h"

enum { SPEAKER = 3, MIC = 4, SPK_OUT = 0x03, MIC_IN = 0x84, FEEDBACK = 0x85 };
static const uint8_t s_descriptors[] = {
    TUD_AUDIO_MIC_SPEAK_DESCRIPTOR_INTERVAL(2, 5, SPK_OUT, MIC_IN, FEEDBACK, 4, 4, 4, 4)
};
static uint8_t s_control[64];
static uint8_t s_mic_data[66];
static uint16_t s_mic_size;
static unsigned s_mic_submissions;
static unsigned s_short_reads;
static bool s_reset_pending;
static unsigned s_rearms;
static unsigned s_transfer_notes;
static unsigned s_pcm_bytes;
static bool s_accept_out;
static bool s_success;
static uint16_t s_reported_bytes;

tusb_speed_t tud_speed_get(void)
{
    return TUSB_SPEED_HIGH;
}

uint8_t *usbd_get_ctrl_buf(void)
{
    return s_control;
}

bool tud_control_status(uint8_t port, const tusb_control_request_t *request)
{
    return true;
}

bool tud_control_xfer(uint8_t port, const tusb_control_request_t *request, void *buf, uint16_t len)
{
    return true;
}

bool usbd_edpt_iso_activate(uint8_t port, const tusb_desc_endpoint_t *ep)
{
    return true;
}

bool usbd_edpt_iso_alloc(uint8_t port, uint8_t addr, uint16_t size)
{
    return true;
}

void usbd_edpt_clear_stall(uint8_t port, uint8_t addr)
{
}

void usbd_edpt_close(uint8_t port, uint8_t addr)
{
}

void usbd_sof_enable(uint8_t port, sof_consumer_t consumer, bool enabled)
{
}

void sv_uac_mic_note_complete(bool ok, uint32_t bytes)
{
    assert(ok);
}

void sv_uac_mic_note_submit(bool accepted)
{
    assert(accepted);
}

void sv_uac_usb_feedback_sent(uint32_t value)
{
}

bool sv_uac_mic_take_fifo_reset(void)
{
    const bool pending = s_reset_pending;
    s_reset_pending = false;
    return pending;
}

void sv_uac_mic_note_short_read(void)
{
    ++s_short_reads;
}

bool usbd_edpt_xfer(uint8_t port, uint8_t addr, uint8_t *buf, uint16_t size, bool is_isr)
{
    if (is_isr && addr == SPK_OUT) {
        ++s_rearms;
        return s_accept_out;
    }
    if (is_isr && addr == MIC_IN) {
        ++s_mic_submissions;
        assert(size <= sizeof(s_mic_data));
        memcpy(s_mic_data, buf, size);
        s_mic_size = size;
    }
    return true;
}

uint16_t sv_uac_spk_ring_receive_isr(const uint8_t *pcm, uint16_t bytes)
{
    s_pcm_bytes += bytes;
    return bytes;
}

void sv_uac_spk_note_transfer(bool success, uint16_t bytes, bool rearmed)
{
    ++s_transfer_notes;
    assert(s_transfer_notes == s_rearms);
    assert(rearmed == s_accept_out);
    s_reported_bytes = bytes;
    s_success = success;
}

static void open_stream(uint8_t interface)
{
    const tusb_control_request_t setup = {
        .bmRequestType = 0x01, .bRequest = TUSB_REQ_SET_INTERFACE,
        .wIndex = interface, .wValue = 1,
    };
    assert(audiod_control_xfer_cb(0, CONTROL_STAGE_SETUP, &setup));
}

static void check_mic(void)
{
    const tusb_control_request_t get_rate = {
        .bmRequestType = 0xa1, .bRequest = 1, .wValue = 0x0100, .wIndex = 0x0402, .wLength = 4,
    };
    uint32_t rate = tu_htole32(CONFIG_UAC_SAMPLE_RATE);
    assert(tud_audio_buffer_and_schedule_control_xfer(0, &get_rate, &rate, sizeof(rate)));
    open_stream(MIC);

    /* Low FIFO selects 62 bytes. The following request asks for 64 with only 62 left. */
    uint8_t pcm[124];
    for (unsigned i = 0; i < sizeof(pcm); ++i) {
        pcm[i] = (uint8_t)(i + 1);
    }
    assert(tud_audio_write(pcm, sizeof(pcm)) == sizeof(pcm));
    for (unsigned i = 0; i < 2; ++i) {
        assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, s_mic_size));
        assert(s_mic_submissions == i + 1 && s_mic_size == 62);
        assert(s_short_reads == i);
        assert(memcmp(s_mic_data, pcm + i * 62, 62) == 0);
    }
    assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, s_mic_size));
    assert(s_mic_submissions == 3 && s_mic_size == 0 && s_short_reads == 1);
    assert(tud_audio_write(pcm, 63) == 63);
    assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, 0));
    assert(s_mic_submissions == 4 && s_mic_size == 62 && s_short_reads == 2);
    assert(tud_audio_write(pcm, 64) == 64);
    assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, s_mic_size));
    assert(s_mic_submissions == 5 && s_mic_size == 64 && s_short_reads == 2);
    assert(memcmp(s_mic_data, pcm, 64) == 0);

    /* Resume must clear buffered samples before calculating the next packet size. */
    assert(tud_audio_write(pcm, sizeof(pcm)) == sizeof(pcm));
    s_reset_pending = true;
    assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, s_mic_size));
    assert(!s_reset_pending && s_mic_size == 0 && s_short_reads == 2);
    assert(tu_fifo_count(tud_audio_get_ep_in_ff()) == 0);
    memset(pcm, 0x5a, sizeof(pcm));
    assert(tud_audio_write(pcm, 64) == 64);
    assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, 0));
    assert(s_mic_submissions == 7 && s_mic_size == 64 && s_short_reads == 2);
    assert(memcmp(s_mic_data, pcm, 64) == 0);
}

/* Drive the actual TinyUSB Audio packet selector for 30 minutes at 1 ms SOF.
 * The producer supplies complete 5 ms frames. The 10 ms batch currently in
 * flight is independent of the capture queue, just like the P4 double buffer. */
static void check_capture_clock(unsigned rate, bool adaptive)
{
    uint8_t batch[640] = {0};
    tu_fifo_t *fifo = tud_audio_get_ep_in_ff();
    const unsigned depth = tu_fifo_depth(fifo);
    unsigned ready = 4800, minimum = ready, phase = 0;
    unsigned pending = ready;
    unsigned held = 0;
    unsigned sent = 0, peak = 0;
    tu_fifo_clear(fifo);
    tud_audio_set_ep_in_fifo_threshold(depth / 2);
    assert(tud_audio_write(batch, sizeof(batch)) == sizeof(batch));
    for (unsigned ms = 0; ms < 1800000; ++ms) {
        phase += rate;
        if (phase >= 160000) {
            phase -= 160000;
            held += 160;
        }
        /* During steady state delay publication by 10 ms once per second. */
        if (!adaptive || ms < 600000 || ms % 1000 >= 10) {
            ready += held;
            held = 0;
        }
        assert(audiod_xfer_isr(0, MIC_IN, XFER_RESULT_SUCCESS, s_mic_size));
        assert(s_mic_size >= 62 && s_mic_size <= 66);
        sent += s_mic_size / 2;
        if (ms % 30000 == 29999) {
            if (sent > peak) {
                peak = sent;
            }
            sent = 0;
        }
        if (tu_fifo_remaining(fifo) >= sizeof(batch)) {
            if (adaptive) {
                tud_audio_set_ep_in_fifo_threshold(uac_mic_threshold_bytes(pending, depth));
            }
            assert(tud_audio_write(batch, sizeof(batch)) == sizeof(batch));
            if (ready < 320) {
                assert(!adaptive);
                printf("fixed threshold drained at %u ms\n", ms);
                return;
            }
            ready -= 320;
            pending = ready;
            if (ready < minimum) {
                minimum = ready;
            }
            assert(ready <= 5120);
        }
    }
    printf("peak 30 s: %u samples\n", peak);
    assert(adaptive && minimum >= 320 && ready < 2400);
    assert(peak <= 960000 + 2560); /* 30 s host window tolerance */
    assert(s_short_reads == 2);
    printf("mic %u Hz 1800 s: minimum %u samples, final %u\n", rate, minimum, ready);
}

static void check_speaker(xfer_result_t result, uint16_t bytes, bool accept_out)
{
    const unsigned before = s_transfer_notes;
    const unsigned pcm_before = s_pcm_bytes;
    s_accept_out = accept_out;
    assert(audiod_xfer_isr(0, SPK_OUT, result, bytes));
    assert(s_transfer_notes == before + 1 && s_rearms == s_transfer_notes);
    assert(s_success == (result == XFER_RESULT_SUCCESS) && s_reported_bytes == bytes);
    assert(s_pcm_bytes == pcm_before + (s_success ? bytes : 0));
}

int main(void)
{
    audiod_init();
    const uint8_t *ac = s_descriptors + s_descriptors[0];
    const uint16_t size = sizeof(s_descriptors) - s_descriptors[0];
    assert(audiod_open(0, (const tusb_desc_interface_t *)ac, size) == size);
    open_stream(SPEAKER);
    check_mic();
    check_capture_clock(32051, false);
    check_capture_clock(32051, true);
    check_capture_clock(32000, true);
    check_capture_clock(31970, true);
    assert(s_transfer_notes == 0);
    check_speaker(XFER_RESULT_SUCCESS, 96, true);
    check_speaker(XFER_RESULT_SUCCESS, 0, true);
    check_speaker(XFER_RESULT_FAILED, 0, true);
    check_speaker(XFER_RESULT_FAILED, 96, true);
    check_speaker(XFER_RESULT_SUCCESS, 96, false);
    puts("V7 TinyUSB IN short reads, FIFO reset and OUT transfer/rearm reporting passed");
    return 0;
}
