#include "tx_control_link.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void expect_packet(sv_mic_tx_link_t *link, uint32_t now, uint8_t channel,
                          const uint8_t expected[4])
{
    uint8_t packet[4];
    assert(link->channel == channel && !link->done);
    assert(sv_mic_tx_link_poll(link, now, packet) == SV_AC710_AUX_SEND);
    assert(memcmp(packet, expected, sizeof(packet)) == 0);
}

static void control(sv_mic_tx_link_t *link, uint8_t channel, uint8_t action,
                    uint16_t tid, uint8_t result)
{
    const uint8_t packet[] = {action, (uint8_t)tid, (uint8_t)(tid >> 8), result};
    sv_mic_tx_link_receive(link, channel, packet, sizeof(packet), 0);
}

static void power(sv_mic_tx_link_t *link, uint8_t header, uint8_t seq, uint8_t lo, uint8_t hi)
{
    const uint8_t packet[] = {header, seq, lo, hi};
    slashvibe_ac710_power_t decoded;
    assert(slashvibe_ac710_power_decode_v7(packet, sizeof(packet), &decoded));
    sv_mic_tx_link_power(link, &decoded);
}

static void sample(sv_mic_tx_link_t *link, uint8_t seq, uint64_t now)
{
    const uint8_t bytes[] = {seq, 100, 0, 0x38, 0xff, 0xe8, 3, 125, 0, 0x1e, 0xfb, 0, 0};
    sv_mic_tx_link_receive(link, 5, bytes, sizeof(bytes), now);
}

static void finish(sv_mic_tx_link_t *link, uint16_t tid, uint16_t value, uint8_t error)
{
    assert(link->done && link->reply.transaction == tid);
    assert(link->reply.value == value && link->reply.error == error);
    uint8_t out[4];
    assert(sv_mic_tx_link_poll(link, 999, out) == SV_AC710_AUX_IDLE);
    sv_mic_tx_link_end(link);
    assert(!link->done && !link->channel);
}

static void test_mixed_frames(void)
{
    sv_mic_tx_link_t link = {0};
    assert(!sv_mic_tx_link_begin(&link, 0x4f, 3, 1));
    assert(!sv_mic_tx_link_begin(&link, 0x21, 50, 1));
    assert(!sv_mic_tx_link_begin(&link, 0x31, 5, 1));
    assert(sv_mic_tx_link_begin(&link, 0x41, 1, 1));
    assert(!sv_mic_tx_link_begin(&link, 0x31, 1, 1));
    expect_packet(&link, 10, 1, (uint8_t[]){0x4f, 0, 0, 1});
    control(&link, 5, 0x4f, 0x1234, 1);
    control(&link, 1, 0x4f, 0x1234, 2);
    uint8_t packet[4];
    assert(sv_mic_tx_link_poll(&link, 20, packet) == SV_AC710_AUX_WAIT);
    control(&link, 1, 0x4f, 0x1234, 1);
    expect_packet(&link, 30, 1, (uint8_t[]){0x41, 0x35, 0x12, 1});
    control(&link, 1, 0x11, 0x0135, 1); /* KEY1 */
    control(&link, 1, 0x28, 0x0435, 0); /* Legacy LED reply. */
    control(&link, 1, 0x41, 0x1234, 0x11);
    control(&link, 6, 0x41, 0x1235, 0x11);
    power(&link, 0x13, 0x35, 80, 1);
    sample(&link, 0x41, 55);
    assert(!link.done && link.sample.received == 1 && !link.sample.stream_generation);
    control(&link, 1, 0x41, 0x1235, 0x11);
    control(&link, 1, 0x41, 0x1235, 0x83);
    finish(&link, 0x1235, 0x11, 0);

    assert(sv_mic_tx_link_begin(&link, 0x31, 2, 1));
    expect_packet(&link, 100, 6, (uint8_t[]){0x4f, 0, 0, 1});
    control(&link, 6, 0x4f, 1, 1);
    expect_packet(&link, 101, 6, (uint8_t[]){0x31, 2, 0, 2});
    assert(sv_mic_tx_link_poll(&link, 350, packet) == SV_AC710_AUX_WAIT);
    control(&link, 6, 0x31, 2, 0x84);
    finish(&link, 2, 0x84, 0x84);
    assert(sv_mic_tx_link_begin(&link, 0x30, 0, 1));
    expect_packet(&link, 352, 6, (uint8_t[]){0x4f, 0, 0, 2});
    sv_mic_tx_link_reset(&link);
    assert(sv_mic_imu_snapshot(&link, 353).stamp.freshness == SV_MIC_NO_SAMPLE);
    assert(sv_mic_tx_link_begin(&link, 0x30, 0, 2));
    expect_packet(&link, 354, 6, (uint8_t[]){0x4f, 0, 0, 3});
    control(&link, 6, 0x4f, 2, 2);
    assert(sv_mic_tx_link_poll(&link, 355, packet) == SV_AC710_AUX_WAIT);
    control(&link, 6, 0x4f, 42, 3);
    expect_packet(&link, 356, 6, (uint8_t[]){0x30, 43, 0, 0});
    control(&link, 6, 0x30, 43, 0x14);
    finish(&link, 43, 0x14, 0);
}

static void test_ping_and_power(void)
{
    sv_mic_tx_link_t link = {.token = UINT8_MAX};
    assert(!sv_mic_tx_link_begin(&link, 0x1e, 1, 1));
    assert(sv_mic_tx_link_begin(&link, 0x1e, 0, 1));
    control(&link, 1, 0x1f, 0xa501, 0x5a);
    expect_packet(&link, 0, 1, (uint8_t[]){0x1e, 1, 0xa5, 0x5a});
    control(&link, 1, 0x1f, 0xa502, 0x5a);
    control(&link, 1, 0x1f, 0xa501, 0x5b);
    control(&link, 1, 0x1e, 0xa501, 0x5a);
    assert(!link.done);
    control(&link, 1, 0x1f, 0xa501, 0x5a);
    finish(&link, 1, 0, 0);

    assert(!sv_mic_tx_link_begin(&link, 0x14, 1, 1));
    assert(sv_mic_tx_link_begin(&link, 0x14, 0, 1));
    power(&link, 0x15, 1, 0xa0, 0x0f);
    expect_packet(&link, 10, 3, (uint8_t[]){0x14, 2, 0, 0});
    power(&link, 0x15, 1, 0xa0, 0x0f);
    power(&link, 0x13, 2, 90, 1);
    power(&link, 0x17, 2, 15, 0);
    assert(!link.done);
    power(&link, 0x15, 2, 0xa0, 0x0f);
    finish(&link, 2, 4000, 0);

    /* Inactivity writes have no deduplication cache. Query after a timeout. */
    uint32_t now = UINT32_MAX - 99;
    uint8_t packet[4];
    assert(sv_mic_tx_link_begin(&link, 0x18, 15, 1));
    expect_packet(&link, now, 3, (uint8_t[]){0x18, 3, 15, 0});
    power(&link, 0x17, 3, 14, 0);
    assert(!link.done);
    assert(sv_mic_tx_link_poll(&link, now + 250, packet) == SV_AC710_AUX_WAIT);
    assert(sv_mic_tx_link_poll(&link, now + 749, packet) == SV_AC710_AUX_WAIT);
    assert(sv_mic_tx_link_poll(&link, now + 750, packet) == SV_AC710_AUX_TIMEOUT);
    sv_mic_tx_link_end(&link);
    assert(sv_mic_tx_link_begin(&link, 0x16, 0, 1));
    expect_packet(&link, 800, 3, (uint8_t[]){0x16, 4, 0, 0});
    power(&link, 0x17, 3, 15, 0);
    assert(!link.done);
    power(&link, 0x17, 4, 15, 0);
    finish(&link, 4, 15, 0);
    assert(sv_mic_tx_link_begin(&link, 0x18, 30, 1));
    expect_packet(&link, 810, 3, (uint8_t[]){0x18, 5, 30, 0});
    power(&link, 0x19, 5, 15, 3);
    assert(!link.done);
    power(&link, 0x19, 5, 30, 3);
    finish(&link, 5, 30, 3);
}

static void imu_reply(sv_mic_tx_link_t *link, uint8_t action, uint8_t tid, uint8_t value)
{
    assert(sv_mic_tx_link_begin(link, action, 0, 7));
    if (tid == 1) {
        expect_packet(link, 0, 5, (uint8_t[]){0x4f, 0, 0, 1});
        control(link, 5, 0x4f, 0, 1);
    }
    expect_packet(link, tid, 5, (uint8_t[]){action, tid, 0, 0});
    control(link, 5, action, tid, value);
    finish(link, tid, value, value >= 0x80 ? value : 0);
}

static void test_uncertain_effects(void)
{
    const uint8_t actions[] = {0x23, 0x24, 0x31};
    for (size_t i = 0; i < sizeof(actions); ++i) {
        sv_mic_tx_link_t link = {0};
        uint8_t ch = actions[i] == 0x31 ? 6 : 5;
        uint8_t arg = ch == 6 ? 1 : 0;
        uint8_t data[4];
        assert(sv_mic_tx_link_begin(&link, actions[i], arg, 3));
        expect_packet(&link, 0, ch, (uint8_t[]){0x4f, 0, 0, 1});
        expect_packet(&link, 250, ch, (uint8_t[]){0x4f, 0, 0, 1});
        control(&link, ch, 0x4f, 0, 1);
        expect_packet(&link, 251, ch, (uint8_t[]){actions[i], 1, 0, arg});
        assert(sv_mic_tx_link_poll(&link, 500, data) == SV_AC710_AUX_WAIT);
        assert(sv_mic_tx_link_poll(&link, 501, data) == SV_AC710_AUX_TIMEOUT);
        control(&link, ch, actions[i], 1, 1);
        assert(!link.done);
        sv_mic_tx_link_end(&link);
        assert(sv_mic_tx_link_begin(&link, ch == 6 ? 0x30 : 0x26, 0, 3));
        expect_packet(&link, 520, ch, (uint8_t[]){0x4f, 0, 0, 2});
    }
}

static void test_haptic_custom(void)
{
    sv_mic_tx_link_t link = {0};
    const sv_ac710_haptic_custom_t custom = {100, 170, 30, 3, 70};
    uint8_t packet[8];
    uint16_t length;
    assert(!sv_mic_tx_link_begin(&link, 0x34, 100, 1));
    assert(!sv_mic_tx_link_begin_custom(&link, NULL, 1));
    assert(sv_mic_tx_link_begin_custom(&link, &custom, 7));
    assert(!sv_mic_tx_link_begin(&link, 0x33, 0xff, 7));
    assert(link.channel == 6 && link.generation == 7);
    assert(sv_mic_tx_link_poll_request(&link, 0, packet, &length) == SV_AC710_AUX_SEND);
    assert(length == 4 && !memcmp(packet, (uint8_t[]){0x4f, 0, 0, 1}, 4));
    assert(sv_mic_tx_link_poll_request(&link, 250, packet, &length) == SV_AC710_AUX_SEND);
    assert(length == 4 && packet[0] == 0x4f);
    control(&link, 6, 0x4f, 0x12ff, 1);
    assert(sv_mic_tx_link_poll_request(&link, 251, packet, &length) == SV_AC710_AUX_SEND);
    assert(length == 8 && !memcmp(packet, (uint8_t[]){0x34, 0, 0x13, 100, 170, 30, 3, 70}, 8));
    control(&link, 6, 0x31, 0x1300, 1);
    control(&link, 6, 0x34, 0x12ff, 1);
    control(&link, 5, 0x34, 0x1300, 1);
    packet[3] = 1;
    sv_mic_tx_link_receive(&link, 6, packet, sizeof(packet), 252);
    assert(!link.done);
    assert(sv_mic_tx_link_poll_request(&link, 500, packet, &length) == SV_AC710_AUX_WAIT);
    assert(!length);
    assert(sv_mic_tx_link_poll_request(&link, 501, packet, &length) == SV_AC710_AUX_TIMEOUT);
    control(&link, 6, 0x34, 0x1300, 1);
    assert(!length && !link.done);
    sv_mic_tx_link_end(&link);

    assert(sv_mic_tx_link_begin(&link, 0x33, 0xff, 8));
    expect_packet(&link, 502, 6, (uint8_t[]){0x4f, 0, 0, 2});
    control(&link, 6, 0x4f, 0x1300, 2);
    assert(sv_mic_tx_link_poll_request(&link, 503, packet, &length) == SV_AC710_AUX_SEND);
    assert(length == 4 && !memcmp(packet, (uint8_t[]){0x33, 1, 0x13, 0xff}, 4));
    control(&link, 6, 0x33, 0x1301, 0x10);
    finish(&link, 0x1301, 0x10, 0);
    assert(sv_mic_tx_link_begin_custom(&link, &custom, 8));
    assert(sv_mic_tx_link_poll_request(&link, 504, packet, &length) == SV_AC710_AUX_SEND);
    assert(length == 8);
    control(&link, 6, 0x34, 0x1302, 0x85);
    finish(&link, 0x1302, 0x85, 0x85);
}

static void test_history(void)
{
    sv_mic_tx_link_t link = {0};
    imu_reply(&link, 0x21, 1, 1);
    sample(&link, 255, 10);
    sample(&link, 0, 30);
    uint32_t series = link.sample.series;
    imu_reply(&link, 0x21, 2, 0);
    sample(&link, 0, 39); /* duplicate after repeated OPEN */
    sv_mic_imu_snapshot_t v = sv_mic_imu_snapshot(&link, 50);
    assert(v.series == series && v.received == 2 && v.has_previous);
    assert(v.previous.sequence == 255 && v.axes.sequence == 0);
    assert(v.previous_age_ms == 40 && v.stamp.age_ms == 20);
    sample(&link, 2, 55);
    assert(!link.sample.has_previous && link.sample.gaps == 1);
    imu_reply(&link, 0x22, 3, 0);
    imu_reply(&link, 0x21, 4, 1);
    sample(&link, 3, 60);
    assert(!link.sample.has_previous && link.sample.series != series);
    sample(&link, 4, 560);
    assert(!link.sample.has_previous);
}

static void test_stream(void)
{
    sv_mic_tx_link_t link = {0};
    imu_reply(&link, 0x21, 1, 1);
    assert(link.sample.stream_generation == 7);
    assert(sv_mic_imu_snapshot(&link, 1).stamp.freshness == SV_MIC_NO_SAMPLE);
    const uint8_t noise[13] = {9};
    sv_mic_tx_link_receive(&link, 1, noise, 13, 2);
    sv_mic_tx_link_receive(&link, 5, noise, 12, 3);
    assert(!link.sample.received);

    const uint64_t start = UINT32_MAX - 20;
    sample(&link, 0xff, start);
    sample(&link, 0xff, start + 99);
    sv_mic_imu_snapshot_t v = sv_mic_imu_snapshot(&link, start + 100);
    assert(v.received == 1 && !v.gaps && v.axes.ay == -200 && v.axes.gy == -1250);
    assert(v.stamp.freshness == SV_MIC_FRESH && v.stamp.age_ms == 100);
    assert(sv_mic_imu_snapshot(&link, start + 101).stamp.freshness == SV_MIC_STALE);
    assert(sv_mic_imu_snapshot(&link, start + UINT32_MAX + 1).stamp.age_ms == UINT32_MAX);
    sample(&link, 1, start + 499);
    assert(link.sample.axes.gap == 1 && link.sample.gaps == 1);
    sample(&link, 1, start + 999);
    assert(link.sample.received == 3 && !link.sample.axes.gap && link.sample.gaps == 1);

    /* Keep sequence continuity for an existing bias or a rejected calibration.
     * An accepted calibration resets the baseline even for pauses below 500 ms. */
    imu_reply(&link, 0x23, 2, 0);
    imu_reply(&link, 0x24, 3, 0x82);
    sample(&link, 4, start + 1020);
    assert(link.sample.axes.gap == 2 && link.sample.gaps == 3);
    imu_reply(&link, 0x24, 4, 1);
    assert(sv_mic_imu_snapshot(&link, start + 1021).stamp.freshness == SV_MIC_NO_SAMPLE);
    imu_reply(&link, 0x26, 5, 99);
    imu_reply(&link, 0x26, 6, 100);
    sample(&link, 45, start + 1100);
    assert(link.sample.received == 5 && !link.sample.axes.gap && link.sample.gaps == 3);
    sv_mic_tx_link_note_ota(&link, 5); /* Read-only QUERY. */
    assert(link.sample.streaming && link.sample.stream_generation == 7);
    sv_mic_tx_link_t updating = link;
    sv_mic_tx_link_note_ota(&updating, 1);
    assert(!updating.sample.streaming && !updating.sample.received);
    imu_reply(&link, 0x22, 7, 0);
    sample(&link, 46, start + 1130);
    assert(link.sample.received == 5 && !link.sample.stream_generation);
    assert(link.sample.stamp.freshness == SV_MIC_NO_SAMPLE);

    /* After a lost OPEN reply, querying status restores sampling only.
     * Event delivery to the original Mac session remains disabled. */
    assert(sv_mic_tx_link_begin(&link, 0x21, 0, 8));
    expect_packet(&link, 10, 5, (uint8_t[]){0x21, 8, 0, 0});
    uint8_t packet[4];
    assert(sv_mic_tx_link_poll(&link, 760, packet) == SV_AC710_AUX_TIMEOUT);
    sv_mic_tx_link_end(&link);
    assert(sv_mic_tx_link_begin(&link, 0x20, 0, 8));
    expect_packet(&link, 761, 5, (uint8_t[]){0x4f, 0, 0, 2});
    control(&link, 5, 0x4f, 8, 2);
    expect_packet(&link, 762, 5, (uint8_t[]){0x20, 9, 0, 0});
    control(&link, 5, 0x21, 8, 0);
    assert(!link.done && !link.sample.stream_generation);
    control(&link, 5, 0x20, 9, 0x12);
    finish(&link, 9, 0x12, 0);
    sample(&link, 90, start + 1140);
    assert(link.sample.received == 6 && !link.sample.stream_generation && !link.sample.axes.gap);
    imu_reply(&link, 0x20, 10, 0x13);
    sample(&link, 91, start + 1160);
    assert(link.sample.received == 6 && link.sample.stamp.freshness == SV_MIC_NO_SAMPLE);
    imu_reply(&link, 0x20, 11, 0x11);
    sample(&link, 100, start + 1180);
    assert(link.sample.received == 7 && !link.sample.stream_generation);
    /* Route 13-byte samples separately even if the sequence equals an action ID. */
    assert(sv_mic_tx_link_begin(&link, 0x20, 0, 8));
    expect_packet(&link, 900, 5, (uint8_t[]){0x20, 12, 0, 0});
    const uint8_t overlapping[13] = {0x20, 12, 0, 0x12};
    sv_mic_tx_link_receive(&link, 5, overlapping, 13, start + 1200);
    assert(!link.done && link.sample.received == 8 && link.sample.axes.sequence == 0x20);
    control(&link, 5, 0x20, 12, 0x10);
    finish(&link, 12, 0x10, 0);
    assert(link.stream_closed && link.sample.stamp.freshness == SV_MIC_NO_SAMPLE);
    sv_mic_tx_link_reset(&link);
    assert(!link.sample.received && !link.sample.gaps && !link.sample.stream_generation);
}

static void test_refresh_and_cursor(void)
{
    sv_mic_tx_link_t link = {.token = UINT8_MAX};
    uint8_t query[4];
    assert(sv_mic_tx_link_background_query(&link, query));
    assert(!memcmp(query, (uint8_t[]){0x11, 1, 0, 0}, 4));
    assert(!sv_mic_tx_link_begin(&link, 0x11, 1, 7));
    assert(sv_mic_tx_link_begin(&link, 0x11, 0, 7));
    expect_packet(&link, 0, 3, (uint8_t[]){0x11, 2, 0, 0});
    assert(!sv_mic_tx_link_background_query(&link, query));
    power(&link, 0x12, 1, 70, 1);
    power(&link, 0x13, 2, 80, 1);
    power(&link, 0x17, 2, 10, 0);
    assert(!link.done);
    power(&link, 0x12, 2, 83, 0x43);
    assert(link.reply.flags == 0x43);
    finish(&link, 2, 83, 0);

    link.aux.channels[1].tag = 0x83;
    assert(sv_mic_tx_link_begin(&link, 0x4f, 5, 7));
    expect_packet(&link, 1, 5, (uint8_t[]){0x4f, 0, 0, 0x84});
    control(&link, 5, 0x4f, 7, 0x83);
    control(&link, 6, 0x4f, 7, 0x84);
    assert(!link.done);
    control(&link, 5, 0x4f, UINT16_MAX, 0x84);
    finish(&link, UINT16_MAX, UINT16_MAX, 0);
    assert(sv_mic_tx_link_begin(&link, 0x20, 0, 7));
    expect_packet(&link, 2, 5, (uint8_t[]){0x20, 1, 0, 0});
}

int main(void)
{
    test_refresh_and_cursor();
    test_mixed_frames();
    test_ping_and_power();
    test_uncertain_effects();
    test_haptic_custom();
    test_history();
    test_stream();
    puts("V7 link channels, late replies, IMU calibration, freshness and pauses passed");
}
