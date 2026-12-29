#include "slashvibe_ac710_power.h"
#include "slashvibe_mic_control_protocol.h"
#include "slashvibe_wire.h"

#include <assert.h>
#include <string.h>

/* Independent vectors from SV_MIC_V2_RX 1501a003, tests/test_uart_protocol_runtime.py. */
static const uint8_t imu_start[] = {
    4, 1, 5, 1, 2, 4, 3, 0x21, 1, 1, 5, 0xa8, 0xf9, 0x92, 0x56, 0
};
static const uint8_t imu_sample[] = {
    4, 1, 5, 0x65, 2, 13, 3, 0x2a, 0x64, 6, 0x38, 0xff, 0xe8, 3, 0x7d,
    3, 0x1e, 0xfb, 1, 5, 0x6d, 0x72, 0x6a, 0xf8, 0
};
static const uint8_t haptic_play[] = {
    4, 1, 6, 1, 2, 4, 3, 0x31, 1, 6, 1, 0xbf, 0xc7, 0x32, 0x54, 0
};

static void check_sample(const slashvibe_mic_uart_frame_t *frame, void *context)
{
    const uint8_t payload[] = {42, 100, 0, 56, 255, 232, 3, 125, 0, 30, 251, 0, 0};
    assert(frame->channel == SLASHVIBE_MIC_UART_CHANNEL_IMU && frame->sequence == 101);
    assert(frame->payload_length == sizeof(payload));
    assert(memcmp(frame->payload, payload, sizeof(payload)) == 0);
    ++*(unsigned *)context;
}

static void test_vectors(void)
{
    uint8_t wire[SLASHVIBE_MIC_UART_MAX_WIRE_RECORD];
    size_t written = 0;
    const uint8_t start[] = {0x21, 1, 0, 0};
    const uint8_t play[] = {0x31, 1, 0, 1};
    assert(slashvibe_mic_uart_encode_v7_frame(5, 1, start, 4, wire, sizeof(wire), &written));
    assert(written == sizeof(imu_start) && memcmp(wire, imu_start, written) == 0);
    assert(slashvibe_mic_uart_encode_v7_frame(6, 1, play, 4, wire, sizeof(wire), &written));
    assert(written == sizeof(haptic_play) && memcmp(wire, haptic_play, written) == 0);
    assert(!slashvibe_mic_uart_encode_v7_frame(6, 0, play, 4, wire, sizeof(wire), &written));
    assert(!slashvibe_mic_uart_encode_v7_frame(5, 1, start, 4, wire, 15, &written));
    assert(written == sizeof(haptic_play));

    slashvibe_mic_uart_protocol_t parser;
    slashvibe_mic_uart_protocol_init_v7(&parser);
    unsigned count = 0;
    memcpy(wire, imu_sample, sizeof(imu_sample));
    wire[7] ^= 1;
    slashvibe_mic_uart_protocol_feed(&parser, wire, sizeof(imu_sample), check_sample, &count);
    assert(count == 0 && parser.counters.crc_errors == 1);
    for (size_t i = 0; i < sizeof(imu_sample); ++i) {
        slashvibe_mic_uart_protocol_feed(&parser, imu_sample + i, 1, check_sample, &count);
    }
    assert(count == 1 && parser.counters.valid_records == 1);
    assert(slashvibe_mic_uart_protocol_partial_bytes(&parser) == 0);

    slashvibe_mic_uart_protocol_init_ac710(&parser);
    slashvibe_mic_uart_protocol_feed(&parser, imu_start, sizeof(imu_start), NULL, NULL);
    slashvibe_mic_uart_protocol_feed(&parser, haptic_play, sizeof(haptic_play), NULL, NULL);
    assert(!parser.counters.valid_records && parser.counters.channel_errors == 2);
    slashvibe_mic_uart_protocol_init(&parser);
    slashvibe_mic_uart_protocol_feed(&parser, imu_sample, sizeof(imu_sample), NULL, NULL);
    assert(!parser.counters.valid_records && parser.counters.channel_errors == 1);
}

/* Build uplink frames with valid CRCs to test direction and length independently
 * of the P4 downlink encoder. */
static bool accepts_uplink(uint8_t channel, uint8_t length)
{
    uint8_t raw[SLASHVIBE_MIC_UART_MAX_DECODED_RECORD] = {1, channel, 1, 0, length, 0};
    uint8_t wire[SLASHVIBE_MIC_UART_MAX_WIRE_RECORD];
    size_t written = 0;
    const size_t prefix = SLASHVIBE_MIC_UART_HEADER_SIZE + length;
    const uint32_t crc = slashvibe_wire_crc32c(raw, prefix);
    for (unsigned i = 0; i < 4; ++i) {
        raw[prefix + i] = (uint8_t)(crc >> (8 * i));
    }
    assert(slashvibe_wire_cobs_encode(raw, prefix + 4, wire, sizeof(wire) - 1, &written));
    wire[written++] = 0;
    slashvibe_mic_uart_protocol_t parser;
    slashvibe_mic_uart_protocol_init_v7(&parser);
    slashvibe_mic_uart_protocol_feed(&parser, wire, written, NULL, NULL);
    return parser.counters.valid_records == 1;
}

static void test_channels(void)
{
    uint8_t payload[SLASHVIBE_MIC_UART_MAX_PAYLOAD] = {0};
    uint8_t wire[SLASHVIBE_MIC_UART_MAX_WIRE_RECORD];
    size_t written;
    assert(SLASHVIBE_MIC_UART_CHANNEL_HAPTIC == 6 && SLASHVIBE_MIC_UART_CHANNEL_MAX == 6);
    for (uint8_t ch = 0; ch <= 7; ++ch) {
        for (uint16_t n = 0; n <= sizeof(payload); ++n) {
            const bool common = ((ch == 1 || ch == 3) && n == 4) || (ch == 4 && n == 8);
            const bool ota = ch == 2 && n >= 1 && n <= 197;
            const bool aux = (ch == 5 || ch == 6) && n == 4;
            const bool up = common || aux || ((ch == 2 || ch == 5) && n == 13);
            assert(accepts_uplink(ch, (uint8_t)n) == up);
            assert(slashvibe_mic_uart_encode_v7_frame(ch, 1, payload, n, wire,
                       sizeof(wire), &written) == (common || ota || aux));
            assert(slashvibe_mic_uart_encode_ac710_frame(ch, 1, payload, n, wire,
                       sizeof(wire), &written) == (common || ota));
            assert(slashvibe_mic_uart_encode_frame(ch, 1, payload, n, wire,
                       sizeof(wire), &written) == (ch == 1 || ch == 2));
        }
    }
}

static void test_haptic_wire(void)
{
    /* RX tests/test_uart_protocol_runtime.py, extended V7 haptic vectors. */
    const uint8_t custom[] = {0x34, 3, 0, 100, 170, 30, 3, 70};
    const uint8_t request[] = {
        4, 1, 6, 3, 2, 8, 3, 0x34, 3, 10, 100, 170, 30, 3, 70, 0xa0, 0xe4, 0xc3, 0x4f, 0,
    };
    const uint8_t accepted[] = {4, 1, 6, 3, 2, 4, 3, 0x34, 3, 6, 1, 0xb7, 0xf4, 0x42, 0x2f, 0};
    const uint8_t disabled[] = {4, 1, 6, 5, 2, 4, 3, 0x34, 5, 6, 0x85, 0xe4, 0xd6, 0xfa, 8, 0};
    const uint8_t mute[] = {0x33, 4, 0, 0};
    const uint8_t off[] = {4, 1, 6, 4, 2, 4, 3, 0x33, 4, 1, 5, 0x13, 0xae, 0x80, 0x4a, 0};
    uint8_t wire[sizeof(request)];
    size_t written = 0;
    assert(slashvibe_mic_uart_encode_v7_frame(6, 4, mute, 4, wire, sizeof(wire), &written));
    assert(written == sizeof(off) && !memcmp(wire, off, written));
    assert(slashvibe_mic_uart_encode_v7_frame(6, 3, custom, 8, wire, sizeof(wire), &written));
    assert(written == sizeof(request) && !memcmp(wire, request, written));
    assert(!slashvibe_mic_uart_encode_v7_frame(6, 3, custom, 4, wire, sizeof(wire), &written));
    assert(!slashvibe_mic_uart_encode_v7_frame(6, 3, custom, 8, wire, sizeof(wire) - 1, &written));
    assert(!slashvibe_mic_uart_encode_v7_frame(6, 3, NULL, 8, wire, sizeof(wire), &written));
    assert(!slashvibe_mic_uart_encode_v7_frame(5, 3, custom, 8, wire, sizeof(wire), &written));
    assert(!slashvibe_mic_uart_encode_ac710_frame(6, 3, custom, 8, wire, sizeof(wire), &written));
    assert(written == sizeof(request));
    uint8_t payload[8] = {0};
    for (unsigned action = 0; action <= UINT8_MAX; ++action) {
        payload[0] = action;
        assert(slashvibe_mic_uart_encode_v7_frame(6, 3, payload, 8, wire, sizeof(wire), &written)
               == (action == 0x34));
    }
    slashvibe_mic_uart_protocol_t parser;
    slashvibe_mic_uart_protocol_init_v7(&parser);
    slashvibe_mic_uart_protocol_feed(&parser, request, sizeof(request), NULL, NULL);
    assert(parser.counters.valid_records == 0);
    slashvibe_mic_uart_protocol_feed(&parser, accepted, sizeof(accepted), NULL, NULL);
    slashvibe_mic_uart_protocol_feed(&parser, disabled, sizeof(disabled), NULL, NULL);
    assert(parser.counters.valid_records == 2);
}

static void test_power(void)
{
    uint8_t request[4];
    const uint8_t queries[] = {0x11, 0x14, 0x16};
    for (size_t i = 0; i < sizeof(queries); ++i) {
        const uint8_t expected[] = {queries[i], 0, 0, 0};
        assert(slashvibe_ac710_power_request(queries[i], 0, 0, request));
        assert(!slashvibe_ac710_power_request(queries[i], 1, 1, request));
        assert(memcmp(request, expected, sizeof(expected)) == 0);
    }
    assert(!slashvibe_ac710_power_request(0x17, 1, 1, request));
    assert(!slashvibe_ac710_power_request(0x18, 1, 1, NULL));
    assert(slashvibe_ac710_power_request(0x18, 1, 0, request));
    assert(slashvibe_ac710_power_request(0x18, 1, 255, request));
    assert(memcmp(request, (uint8_t[]){0x18, 1, 255, 0}, 4) == 0);

    slashvibe_ac710_power_t out;
    assert(slashvibe_ac710_power_decode_v7((uint8_t[]){0x12, 0, 90, 7}, 4, &out));
    assert(out.measurement_valid && out.percent == 90 && out.charging && out.external_power);
    assert(slashvibe_ac710_power_decode_v7((uint8_t[]){0x13, 0, 255, 0x42}, 4, &out));
    assert(!out.measurement_valid && out.external_weak && out.sequence == 0);
    assert(slashvibe_ac710_power_decode_v7((uint8_t[]){0x15, 1, 0xff, 0xff}, 4, &out));
    assert(!out.measurement_valid);
    assert(slashvibe_ac710_power_decode_v7((uint8_t[]){0x15, 1, 0x68, 0x10}, 4, &out));
    assert(out.measurement_valid && out.voltage_mv == 4200);
    assert(slashvibe_ac710_power_decode_v7((uint8_t[]){0x17, 1, 255, 0}, 4, &out));
    assert(out.kind == 7 && out.inactivity_minutes == 255);
    assert(slashvibe_ac710_power_decode_v7((uint8_t[]){0x19, 2, 30, 3}, 4, &out));
    const uint8_t invalid[][4] = {
        {0x17, 1, 5, 1}, {0x19, 1, 5, 4}, {0x19, 1, 5, 0}, {0x15, 1, 0, 0},
        {0x15, 1, 0x9b, 0x10}, {0x12, 1, 101, 1}, {0x13, 1, 0, 0}, {0x12, 1, 30, 0x21},
        {0x13, 1, 30, 0x81}, {0x12, 1, 30, 5}, {0x12, 1, 30, 15}, {0x13, 1, 255, 16},
        {0x18, 1, 5, 0}, {0x27, 1, 5, 0},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        assert(!slashvibe_ac710_power_decode_v7(invalid[i], 4, &out));
        assert(out.kind == 9 && out.inactivity_minutes == 30 && out.error == 3);
    }
    assert(slashvibe_ac710_power_decode(invalid[0], 4, &out));
    assert(out.kind == 7 && out.inactivity_status == 1);
}

int main(void)
{
    test_vectors();
    test_channels();
    test_haptic_wire();
    test_power();
    return 0;
}
