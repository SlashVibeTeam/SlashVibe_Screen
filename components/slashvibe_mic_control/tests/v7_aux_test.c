#include "sv_ac710_aux.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Compare the V7 AUX encoder output with fixed four-byte control vectors. */
static void expect_send(sv_ac710_aux_t *s, uint8_t channel, uint32_t now,
                        uint8_t action, uint16_t tid, uint8_t arg)
{
    uint8_t out[4];
    const uint8_t expected[] = {action, (uint8_t)tid, (uint8_t)(tid >> 8), arg};
    assert(sv_ac710_aux_poll(s, channel, now, out) == SV_AC710_AUX_SEND);
    assert(memcmp(out, expected, sizeof(expected)) == 0);
}

static void expect_reply(sv_ac710_aux_t *s, uint8_t channel, uint8_t action,
                         uint16_t tid, uint8_t result)
{
    const uint8_t payload[] = {action, (uint8_t)tid, (uint8_t)(tid >> 8), result};
    sv_ac710_aux_reply_t reply = {0};
    assert(sv_ac710_aux_receive(s, channel, payload, sizeof(payload), &reply));
    assert(reply.channel == channel && reply.action == action);
    assert(reply.tid == tid && reply.result == result);
    assert(!sv_ac710_aux_receive(s, channel, payload, sizeof(payload), &reply));
}

static void sync_cursor(sv_ac710_aux_t *s, uint8_t channel, uint8_t tag, uint16_t tid)
{
    assert(sv_ac710_aux_begin(s, channel, 0x4f, tag));
    expect_send(s, channel, 0, 0x4f, 0, tag);
    expect_reply(s, channel, 0x4f, tid, tag);
}

static void test_interleaving(void)
{
    sv_ac710_aux_t s = {0};
    sv_ac710_aux_reply_t reply = {.tid = 123};
    uint8_t out[4] = {0};
    assert(sv_ac710_aux_begin(&s, 1, 0x41, 1));
    assert(sv_ac710_aux_begin(&s, 5, 0x21, 0));
    assert(sv_ac710_aux_begin(&s, 6, 0x31, 2));
    assert(!sv_ac710_aux_begin(&s, 6, 0x31, 3));
    const uint8_t old[] = {0x4f, 0x34, 0x12, 0xa1};
    assert(!sv_ac710_aux_receive(&s, 1, old, sizeof(old), &reply));
    for (uint8_t ch = 1; ch <= 6; ++ch) {
        if (ch != 1 && ch != 5 && ch != 6) {
            assert(sv_ac710_aux_poll(&s, ch, 0, out) == SV_AC710_AUX_IDLE);
            continue;
        }
        expect_send(&s, ch, 0, 0x4f, 0, 1);
    }
    const uint8_t led_cursor[] = {0x4f, 0x34, 0x12, 1};
    const uint8_t new_cursor[] = {0x4f, 0, 0, 1};
    const uint8_t max_cursor[] = {0x4f, 0xff, 0xff, 1};
    assert(!sv_ac710_aux_receive(&s, 1, old, 4, &reply));
    assert(sv_ac710_aux_poll(&s, 1, 30, out) == SV_AC710_AUX_WAIT);
    assert(!sv_ac710_aux_receive(&s, 5, new_cursor, 4, &reply));
    assert(!sv_ac710_aux_receive(&s, 1, led_cursor, 4, &reply));
    assert(!sv_ac710_aux_receive(&s, 6, max_cursor, 4, &reply));
    const uint8_t play[] = {0x31, 1, 0, 1};
    assert(!sv_ac710_aux_receive(&s, 6, play, 4, &reply)); /* PLAY has yet to be sent. */
    expect_send(&s, 6, 31, 0x31, 1, 2);
    expect_send(&s, 1, 31, 0x41, 0x1235, 1);
    expect_send(&s, 5, 31, 0x21, 1, 0);
    assert(!sv_ac710_aux_receive(&s, 5, play, 4, &reply));
    assert(!sv_ac710_aux_receive(&s, 6, play, 3, &reply));
    const uint8_t wrong_tid[] = {0x31, 2, 0, 1};
    const uint8_t key[] = {0x11, 0x35, 0x12, 1};
    assert(!sv_ac710_aux_receive(&s, 6, wrong_tid, 4, &reply));
    assert(!sv_ac710_aux_receive(&s, 1, key, 4, &reply));
    assert(!sv_ac710_aux_receive(&s, 1, led_cursor, 4, &reply));
    assert(reply.tid == 123);
    expect_reply(&s, 5, 0x21, 1, 1);
    expect_reply(&s, 6, 0x31, 1, 1);
    expect_reply(&s, 1, 0x41, 0x1235, 0x11);
    assert(sv_ac710_aux_begin(&s, 6, 0x30, 0));
    expect_send(&s, 6, 99, 0x30, 2, 0);
    expect_reply(&s, 6, 0x30, 2, 0x14);
}

static void test_recovery(void)
{
    sv_ac710_aux_t s = {0};
    sv_ac710_aux_reply_t reply;
    uint8_t out[4] = {0};
    sync_cursor(&s, 6, 0x84, 0xfffe); /* The high-bit tag is valid even though it equals STALE. */
    assert(sv_ac710_aux_begin(&s, 6, 0x31, 4));
    uint32_t now = UINT32_MAX - 120;
    expect_send(&s, 6, now, 0x31, 0xffff, 4);
    assert(sv_ac710_aux_poll(&s, 6, now + 249, out) == SV_AC710_AUX_WAIT);
    expect_send(&s, 6, now + 250, 0x31, 0xffff, 4);
    expect_send(&s, 6, now + 500, 0x31, 0xffff, 4);
    expect_reply(&s, 6, 0x31, 0xffff, 0x82);
    assert(sv_ac710_aux_poll(&s, 6, now + 750, out) == SV_AC710_AUX_IDLE);
    assert(sv_ac710_aux_begin(&s, 6, 0x31, 1));
    expect_send(&s, 6, 900, 0x31, 1, 1);
    expect_reply(&s, 6, 0x31, 1, 0x84);
    assert(sv_ac710_aux_poll(&s, 6, 1200, out) == SV_AC710_AUX_IDLE);
    assert(sv_ac710_aux_begin(&s, 6, 0x30, 0));
    expect_send(&s, 6, 1201, 0x4f, 0, 0x85);
    const uint8_t cursor[] = {0x4f, 42, 0, 0x85};
    assert(!sv_ac710_aux_receive(&s, 6, cursor, 4, &reply));
    expect_send(&s, 6, 1300, 0x30, 43, 0);
    expect_reply(&s, 6, 0x30, 43, 0x10);

    sync_cursor(&s, 5, 0xff, 0);
    assert(sv_ac710_aux_begin(&s, 5, 0x24, 0));
    for (unsigned i = 0; i < 3; ++i) {
        expect_send(&s, 5, i * 250, 0x24, 1, 0);
    }
    assert(sv_ac710_aux_poll(&s, 5, 749, out) == SV_AC710_AUX_WAIT);
    assert(sv_ac710_aux_poll(&s, 5, 750, out) == SV_AC710_AUX_TIMEOUT);
    assert(sv_ac710_aux_poll(&s, 5, 1000, out) == SV_AC710_AUX_IDLE);
    assert(sv_ac710_aux_begin(&s, 5, 0x26, 0));
    expect_send(&s, 5, 1001, 0x4f, 0, 1);
    expect_send(&s, 5, 1251, 0x4f, 0, 1);
    assert(sv_ac710_aux_poll(&s, 5, 2000, out) == SV_AC710_AUX_TIMEOUT);
    assert(sv_ac710_aux_begin(&s, 5, 0x26, 0));
    expect_send(&s, 5, 2001, 0x4f, 0, 2);
    sv_ac710_aux_reset(&s);
    assert(sv_ac710_aux_poll(&s, 5, 2251, out) == SV_AC710_AUX_IDLE);
    assert(sv_ac710_aux_begin(&s, 5, 0x26, 0));
    expect_send(&s, 5, 2252, 0x4f, 0, 3);
    const uint8_t late[] = {0x4f, 0, 0, 2};
    assert(!sv_ac710_aux_receive(&s, 5, late, 4, &reply));
    assert(sv_ac710_aux_poll(&s, 5, 2253, out) == SV_AC710_AUX_WAIT);
    sv_ac710_aux_cancel(&s, 5);
    assert(sv_ac710_aux_poll(&s, 5, 2502, out) == SV_AC710_AUX_IDLE);
    assert(sv_ac710_aux_begin(&s, 6, 0x32, 0));
    expect_send(&s, 6, 2502, 0x4f, 0, 0x86);
}

static void test_command_values(void)
{
    const struct {
        uint8_t channel, action, arg, first, last;
    } commands[] = {
        {1, 0x40, 0, 0x10, 0x11}, {1, 0x41, 0, 0x10, 0x10}, {1, 0x41, 1, 0x11, 0x11},
        {5, 0x20, 0, 0x10, 0x13}, {5, 0x21, 0, 0, 1}, {5, 0x22, 0, 0, 0},
        {5, 0x23, 0, 0, 1}, {5, 0x24, 0, 1, 1}, {5, 0x25, 0, 0, 0}, {5, 0x26, 0, 0, 104},
        {6, 0x30, 0, 0x10, 0x14}, {6, 0x31, 1, 1, 1}, {6, 0x31, 2, 1, 1},
        {6, 0x31, 3, 1, 1}, {6, 0x31, 4, 1, 1}, {6, 0x32, 0, 0, 0},
        {6, 0x33, 0, 0x10, 0x10}, {6, 0x33, 1, 0x11, 0x11},
        {6, 0x33, 0xff, 0x10, 0x11},
    };
    assert(!sv_ac710_aux_valid(1, 0x41, 2));
    assert(!sv_ac710_aux_valid(1, 0x24, 0));
    assert(!sv_ac710_aux_valid(5, 0x21, 52));
    assert(!sv_ac710_aux_valid(6, 0x31, 0));
    assert(!sv_ac710_aux_valid(6, 0x31, 5));
    for (unsigned arg = 0; arg <= UINT8_MAX; ++arg) {
        assert(sv_ac710_aux_valid(6, 0x33, arg) == (arg <= 1 || arg == 0xff));
        assert(!sv_ac710_aux_valid(6, 0x34, arg));
        assert(!sv_ac710_aux_valid(5, 0x33, arg));
    }
    assert(!sv_ac710_aux_valid(6, 0x4f, 0));
    assert(!sv_ac710_aux_valid(3, 0x4f, 0xa3));
    assert(!sv_ac710_aux_valid(5, 0x30, 0));
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        uint8_t ch = commands[i].channel;
        for (unsigned v = 0; v <= UINT8_MAX; ++v) {
            sv_ac710_aux_t s = {0};
            sync_cursor(&s, ch, 0xa3, 0x2a);
            assert(sv_ac710_aux_begin(&s, ch, commands[i].action, commands[i].arg));
            expect_send(&s, ch, 1, commands[i].action, 0x2b, commands[i].arg);
            const uint8_t packet[4] = {commands[i].action, 0x2b, 0, (uint8_t)v};
            sv_ac710_aux_reply_t reply;
            bool valid = (v >= commands[i].first && v <= commands[i].last) ||
                         (v >= 0x80 && v <= 0x84) || (v == 0x85 && commands[i].action == 0x31);
            assert(sv_ac710_aux_receive(&s, ch, packet, 4, &reply) == valid);
            if (valid) {
                assert(reply.result == v && reply.tid == 0x2b);
            } else {
                expect_send(&s, ch, 251, commands[i].action, 0x2b, commands[i].arg);
            }
        }
    }
}

static void test_haptic_custom(void)
{
    const sv_ac710_haptic_custom_t invalid[] = {
        {0, 175, 10, 1, 0}, {101, 175, 10, 1, 0},
        {50, 164, 10, 1, 0}, {50, 186, 10, 1, 0},
        {50, 175, 9, 1, 0}, {50, 175, 46, 1, 0},
        {50, 175, 10, 0, 45}, {50, 175, 10, 4, 45},
        {50, 175, 10, 1, 45}, {50, 175, 10, 2, 0},
        {50, 175, 10, 2, 44}, {50, 175, 10, 3, 251},
    };
    sv_ac710_aux_t s = {0};
    assert(!sv_ac710_aux_begin_custom(&s, NULL));
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        assert(!sv_ac710_aux_begin_custom(&s, &invalid[i]));
    }
    const sv_ac710_haptic_custom_t one = {1, 165, 10, 1, 0};
    const sv_ac710_haptic_custom_t two = {55, 175, 30, 2, 45};
    assert(sv_ac710_haptic_custom_valid(&one) && sv_ac710_haptic_custom_valid(&two));
    for (unsigned v = 0; v <= UINT8_MAX; ++v) {
        sync_cursor(&s, 6, 0x85, 0xffff);
        sv_ac710_haptic_custom_t custom = {100, 185, 45, 3, 250};
        assert(sv_ac710_aux_begin_custom(&s, &custom));
        assert(!sv_ac710_aux_begin_custom(&s, &one));
        custom = one;
        uint8_t short_packet[4], out[8];
        uint16_t length = 0;
        assert(sv_ac710_aux_poll(&s, 6, 0, short_packet) == SV_AC710_AUX_IDLE);
        assert(sv_ac710_aux_poll_request(&s, 6, 0, out, &length) == SV_AC710_AUX_SEND);
        assert(length == 8 && !memcmp(out, (uint8_t[]){0x34, 1, 0, 100, 185, 45, 3, 250}, 8));
        const uint8_t packet[] = {0x34, 1, 0, (uint8_t)v};
        sv_ac710_aux_reply_t reply;
        const bool valid = v == 1 || (v >= 0x80 && v <= 0x85);
        assert(sv_ac710_aux_receive(&s, 6, packet, 4, &reply) == valid);
        if (!valid) {
            assert(sv_ac710_aux_poll_request(&s, 6, 250, out, &length) == SV_AC710_AUX_TIMEOUT);
            assert(length == 0);
        }
    }
}

static void test_samples(void)
{
    sv_ac710_aux_t s = {0};
    sv_ac710_imu_sample_t v;
    uint8_t p[] = {42, 100, 0, 0x38, 0xff, 0xe8, 3, 125, 0, 0x1e, 0xfb, 0, 0};
    assert(sv_ac710_aux_sample(&s, p, sizeof(p), &v));
    assert(v.sequence == 42 && v.gap == 0 && v.ax == 100 && v.ay == -200 && v.az == 1000);
    assert(v.gx == 125 && v.gy == -1250 && v.gz == 0);
    p[1] = 0;
    assert(!sv_ac710_aux_sample(&s, p, sizeof(p), &v) && v.ax == 100);
    p[0] = 46;
    assert(!sv_ac710_aux_sample(&s, p, 4, &v));
    assert(sv_ac710_aux_sample(&s, p, sizeof(p), &v) && v.gap == 3);
    sync_cursor(&s, 5, 1, 0);
    assert(sv_ac710_aux_begin(&s, 5, 0x24, 0));
    expect_send(&s, 5, 0, 0x24, 1, 0);
    expect_reply(&s, 5, 0x24, 1, 1);
    p[0] = 255;
    assert(sv_ac710_aux_sample(&s, p, sizeof(p), &v) && !v.gap);
    p[0] = 0;
    p[2] = 0x80;
    p[11] = 0xff;
    p[12] = 0x7f;
    assert(sv_ac710_aux_sample(&s, p, sizeof(p), &v) && !v.gap);
    assert(v.ax == INT16_MIN && v.gz == INT16_MAX);
    sv_ac710_aux_sample_reset(&s);
    assert(sv_ac710_aux_sample(&s, p, sizeof(p), &v) && !v.gap);
    sv_ac710_aux_reset(&s);
    assert(sv_ac710_aux_sample(&s, p, sizeof(p), &v) && !v.gap);
}

int main(void)
{
    test_interleaving();
    test_recovery();
    test_command_values();
    test_haptic_custom();
    test_samples();
    puts("V7 AUX LED, IMU, haptic, cursor, retries, stale replies and IMU sequences passed");
}
