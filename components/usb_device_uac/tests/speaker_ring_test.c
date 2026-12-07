#include "uac_speaker_ring.h"
#include "uac_speaker_period.h"

#include <assert.h>

enum {
    CAPACITY = 100 * 1024,
    PACKET_BYTES = 64,
    PERIOD_BYTES = 384,
    FRAME_BYTES = 2,
};

static uint8_t storage[CAPACITY];

static uint16_t sample_at(size_t offset)
{
    return (uint16_t)(offset / FRAME_BYTES);
}

static void push_packet(uac_speaker_ring_t *ring, size_t offset)
{
    uint8_t packet[PACKET_BYTES];
    for (size_t at = 0; at < sizeof(packet); at += FRAME_BYTES) {
        const uint16_t sample = sample_at(offset + at);
        packet[at] = (uint8_t)sample;
        packet[at + 1] = (uint8_t)(sample >> 8);
    }
    uac_speaker_ring_write(ring, storage, sizeof(storage), packet, sizeof(packet));
}

static void expect_pcm(uac_speaker_ring_t *ring, size_t offset, size_t bytes)
{
    uint8_t pcm[PERIOD_BYTES];
    uac_speaker_ring_read(ring, storage, sizeof(storage), pcm, bytes);
    for (size_t at = 0; at < bytes; at += FRAME_BYTES) {
        const uint16_t sample = pcm[at] | ((uint16_t)pcm[at + 1] << 8);
        assert(sample == sample_at(offset + at));
    }
}

int main(void)
{
    uac_speaker_ring_t ring = {0};
    const size_t overrun = 3 * PACKET_BYTES;
    for (size_t offset = 0; offset < CAPACITY + overrun; offset += PACKET_BYTES) {
        push_packet(&ring, offset);
    }
    assert(ring.count == CAPACITY);
    assert(uac_speaker_period_read(ring.count, PERIOD_BYTES, FRAME_BYTES, 0, 6) == PERIOD_BYTES);

    size_t offset = overrun;
    while (ring.count >= PERIOD_BYTES) {
        expect_pcm(&ring, offset, PERIOD_BYTES);
        offset += PERIOD_BYTES;
    }
    assert(uac_speaker_period_read(ring.count, PERIOD_BYTES, FRAME_BYTES, 5, 6) == 0);
    const uint16_t tail = uac_speaker_period_read(ring.count, PERIOD_BYTES, FRAME_BYTES, 6, 6);
    assert(tail == CAPACITY % PERIOD_BYTES);
    expect_pcm(&ring, offset, tail);
    assert(ring.count == 0);

    push_packet(&ring, CAPACITY + overrun);
    ring = (uac_speaker_ring_t){0};
    push_packet(&ring, 0);
    assert(ring.count == PACKET_BYTES);
    expect_pcm(&ring, 0, PACKET_BYTES);

    /* A USB packet can straddle the physical end even if it is PCM-aligned. */
    ring = (uac_speaker_ring_t){
        .read_pos = CAPACITY - FRAME_BYTES, .write_pos = CAPACITY - FRAME_BYTES,
    };
    push_packet(&ring, 0);
    expect_pcm(&ring, 0, PACKET_BYTES);
    assert(ring.count == 0);
}
