#pragma once

/* Included by the P4/RX/TX host loopback for peers with 8-byte channel 6.
 * Pulses count AW86233 GO writes against the TX fixture, never physical motion. */
extern void rx_wrong_length(uint16_t sequence, const uint8_t *data, uint16_t length);
extern void tx_set_link(int connected);
extern unsigned tx_pulses(void);
extern unsigned tx_check_idle(void);
extern unsigned tx_saves(void);

static const sv_ac710_haptic_custom_t s_triple = {100, 170, 30, 3, 70};
static const sv_ac710_haptic_custom_t s_long = {100, 175, 45, 3, 250};

static void send_custom(const sv_ac710_haptic_custom_t *pattern, uint8_t expected)
{
    uint8_t payload[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE];
    uint16_t length;
    assert(sv_mic_tx_link_begin_custom(&s_link, pattern, 42));
    assert(s_link.channel == SV_AC710_AUX_HAPTIC);
    assert(sv_mic_tx_link_poll_request(&s_link, s_now, payload, &length) == SV_AC710_AUX_SEND);
    if (payload[0] == SV_AC710_AUX_GET_CURSOR) {
        assert(length == 4);
        send_request(s_link.channel, payload, length);
        assert(sv_mic_tx_link_poll_request(&s_link, s_now, payload, &length) == SV_AC710_AUX_SEND);
    }
    const uint8_t args[] = {
        pattern->strength, pattern->frequency_hz, pattern->duration_ms,
        pattern->count, pattern->interval_ms,
    };
    assert(length == 8 && payload[0] == 0x34 && !memcmp(payload + 3, args, sizeof(args)));
    send_request(s_link.channel, payload, length);
    assert(!memcmp(s_haptic_reply, payload, 3) && s_haptic_reply[3] == expected);
    assert(s_link.done && s_link.reply.value == expected);
    assert(s_link.reply.error == (expected >= SV_AC710_AUX_INVALID ? expected : 0));
    sv_mic_tx_link_end(&s_link);
}

/* Use explicit transaction IDs only in the isolated fixture. A newer state
 * query would replace the cached receipt before the replay can be checked. */
static void raw_command(const uint8_t *payload, uint16_t length, uint8_t result)
{
    assert(!s_link.channel);
    memset(s_haptic_reply, 0, sizeof(s_haptic_reply));
    send_request(SV_AC710_AUX_HAPTIC, payload, length);
    assert(!memcmp(s_haptic_reply, payload, 3) && s_haptic_reply[3] == result);
}

static unsigned finish_effect(unsigned before, unsigned count)
{
    advance(50);
    request(SV_AC710_AUX_HAPTIC_GET_STATE, 0, 0x10);
    assert(tx_pulses() == before + count);
    return tx_check_idle();
}

static void check_preset(unsigned preset)
{
    static const unsigned counts[] = {0, 1, 2, 1, 3};
    unsigned before = tx_pulses();
    request(SV_AC710_AUX_HAPTIC_PLAY, preset, 1);
    finish_effect(before, counts[preset]);
}

static void check_invalid_inputs(void)
{
    /* X03. Each invalid parameter reaches TX even though the P4 API rejects it. */
    const unsigned before = tx_pulses();
    uint16_t tid = s_link.reply.transaction;
    assert(tid < 0xf0); /* The malformed packet vectors below use a zero high byte. */
    assert(!sv_mic_tx_link_begin(&s_link, SV_AC710_AUX_HAPTIC_PLAY, 5, 42));
    assert(!sv_mic_tx_link_begin(&s_link, SV_AC710_AUX_HAPTIC_ENABLE, 2, 42));
    raw_command((uint8_t[]){0x31, ++tid, 0, 5}, 4, 0x80);
    raw_command((uint8_t[]){0x33, ++tid, 0, 2}, 4, 0x80);
    static const uint8_t invalid[][2] = {
        {3, 0}, {3, 101}, {4, 164}, {4, 186}, {5, 9}, {5, 46},
        {6, 0}, {6, 4}, {7, 44}, {7, 251}, {7, 1},
    };
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        uint8_t packet[] = {0x34, ++tid, 0, 100, 170, 30, 3, 70};
        if (invalid[i][0] == 7 && invalid[i][1] == 1) {
            packet[4] = 175;
            packet[5] = 45;
            packet[6] = 1;
        }
        packet[invalid[i][0]] = invalid[i][1];
        sv_ac710_haptic_custom_t pattern = {
            packet[3], packet[4], packet[5], packet[6], packet[7],
        };
        assert(!sv_mic_tx_link_begin_custom(&s_link, &pattern, 42));
        raw_command(packet, sizeof(packet), 0x80);
        tx_check_idle();
    }
    uint8_t malformed[][8] = {{0x34, tid + 1, 0, 100}, {0x31, tid + 2, 0, 1}};
    for (unsigned i = 0; i < 2; ++i) {
        const uint16_t length = i ? 8 : 4;
        uint8_t wire[SLASHVIBE_MIC_UART_MAX_WIRE_RECORD];
        size_t size;
        uint16_t *seq = &s_tx[SV_AC710_AUX_HAPTIC];
        *seq = slashvibe_mic_uart_sequence_next(*seq);
        assert(!slashvibe_mic_uart_encode_v7_frame(6, *seq, malformed[i], length, wire,
                                                   sizeof(wire), &size));
        const unsigned controls = s_controls;
        rx_wrong_length(*seq, malformed[i], length);
        advance(25);
        assert(s_controls == controls);
        tx_check_idle();
    }
    request(SV_AC710_AUX_GET_CURSOR, SV_AC710_AUX_HAPTIC, tid);
    finish_effect(before, 0);
    check_preset(1);
}

static void check_replays(void)
{
    /* X04. An identical retry gets the old receipt, never another GO. */
    unsigned before = tx_pulses();
    send_custom(&s_triple, 1);
    uint8_t packet[] = {0x34, s_haptic_reply[1], s_haptic_reply[2], 100, 170, 30, 3, 70};
    advance(25);
    assert(tx_pulses() == before + 3);
    raw_command(packet, sizeof(packet), 1);
    packet[7] = 71;
    raw_command(packet, sizeof(packet), 0x84);
    packet[7] = 70;
    raw_command(packet, sizeof(packet), 1);
    finish_effect(before, 3);
    raw_command(packet, sizeof(packet), 0x84); /* Superseded by the state query. */
    finish_effect(before, 3);

    /* X05. A busy receipt must remain busy even after the original effect ends. */
    before = tx_pulses();
    send_custom(&s_long, 1);
    advance(5);
    request(SV_AC710_AUX_HAPTIC_GET_STATE, 0, 0x12);
    request(SV_AC710_AUX_HAPTIC_PLAY, 1, SV_AC710_AUX_BUSY);
    const uint8_t click[] = {0x31, s_haptic_reply[1], s_haptic_reply[2], 1};
    advance(50);
    raw_command(click, sizeof(click), 0x82);
    finish_effect(before, 3);
    check_preset(1);
}

static void check_custom_recovery(void)
{
    /* Reach 0xfffe in two valid forward steps. Start the P4 unsynchronized. */
    raw_command((uint8_t[]){0x30, 0xff, 0x7f, 0}, 4, 0x10);
    raw_command((uint8_t[]){0x30, 0xfe, 0xff, 0}, 4, 0x10);
    sv_mic_tx_link_reset(&s_link);
    const unsigned before = tx_pulses();
    send_custom(&s_triple, 1);
    assert(s_link.reply.transaction == UINT16_MAX);
    finish_effect(before, 3);
    assert(s_link.reply.transaction == 1);

    /* A lost custom PLAY receipt must not lead to a second automatic PLAY. */
    uint8_t payload[SV_AC710_AUX_HAPTIC_CUSTOM_SIZE];
    uint16_t length;
    assert(sv_mic_tx_link_begin_custom(&s_link, &s_triple, 42));
    assert(sv_mic_tx_link_poll_request(&s_link, s_now, payload, &length) == SV_AC710_AUX_SEND);
    assert(length == 8 && payload[0] == 0x34 && payload[1] == 2 && !payload[2]);
    s_drop_channel = SV_AC710_AUX_HAPTIC;
    s_drop_action = SV_AC710_AUX_HAPTIC_PLAY_CUSTOM;
    send_request(s_link.channel, payload, length);
    assert(!s_drop_channel && !s_link.done);
    advance(12);
    assert(sv_mic_tx_link_poll_request(&s_link, s_now, payload, &length) == SV_AC710_AUX_WAIT);
    assert(length == 0);
    advance(1);
    assert(sv_mic_tx_link_poll_request(&s_link, s_now, payload, &length) == SV_AC710_AUX_TIMEOUT);
    assert(length == 0);
    sv_mic_tx_link_end(&s_link);
    finish_effect(before, 6);
    assert(s_link.reply.transaction == 3);
}

static void check_haptic_cases(void)
{
    unsigned before = tx_pulses();
    request(SV_AC710_AUX_HAPTIC_ENABLE, SV_AC710_AUX_HAPTIC_QUERY, 0x11);
    send_custom(&s_long, 1);
    advance(5);
    assert(tx_pulses() == before + 1);
    s_drop_channel = SV_AC710_AUX_HAPTIC;
    s_drop_action = SV_AC710_AUX_HAPTIC_ENABLE;
    request(SV_AC710_AUX_HAPTIC_ENABLE, 0, 0x10);
    assert(!s_drop_channel && tx_saves() == 1);
    request(SV_AC710_AUX_HAPTIC_ENABLE, 0, 0x10);
    request(SV_AC710_AUX_HAPTIC_ENABLE, SV_AC710_AUX_HAPTIC_QUERY, 0x10);
    request(SV_AC710_AUX_HAPTIC_PLAY, 1, SV_AC710_AUX_DISABLED);
    send_custom(&s_triple, SV_AC710_AUX_DISABLED);
    request(SV_AC710_AUX_HAPTIC_GET_STATE, 0, 0x10);
    request(SV_AC710_AUX_HAPTIC_STOP, 0, 0);
    request(SV_AC710_AUX_HAPTIC_ENABLE, 1, 0x11);
    request(SV_AC710_AUX_HAPTIC_ENABLE, 1, 0x11);
    assert(tx_saves() == 2);
    finish_effect(before, 1);

    /* X01/X02. Verify drive codes and pulse counts at the five boundaries. */
    static const sv_ac710_haptic_custom_t patterns[] = {
        {50, 175, 45, 1, 0}, {100, 175, 45, 1, 0}, {1, 165, 10, 1, 0},
        {100, 185, 30, 2, 45}, {100, 185, 45, 3, 250},
    };
    static const unsigned levels[] = {30, 60, 1, 60, 60};
    for (unsigned i = 0; i < sizeof(patterns) / sizeof(patterns[0]); ++i) {
        before = tx_pulses();
        send_custom(&patterns[i], 1);
        assert(finish_effect(before, patterns[i].count) == levels[i]);
    }
    check_invalid_inputs();
    check_replays();

    /* X06. Neither overlapping command may be queued for later playback. */
    before = tx_pulses();
    send_custom(&s_long, 1);
    advance(5);
    request(SV_AC710_AUX_IMU_RECALIBRATE, 0, SV_AC710_AUX_BUSY);
    finish_effect(before, 3);
    request(SV_AC710_AUX_IMU_RECALIBRATE, 0, 1);
    request(SV_AC710_AUX_HAPTIC_PLAY, 1, SV_AC710_AUX_BUSY);
    send_custom(&s_triple, SV_AC710_AUX_BUSY);
    request(SV_AC710_AUX_IMU_CANCEL_CALIBRATION, 0, 0);
    finish_effect(before, 3);
    check_preset(1);

    /* X07. Simulate the TX disconnect hook between the first and second pulse. */
    before = tx_pulses();
    send_custom(&s_long, 1);
    advance(5);
    assert(tx_pulses() == before + 1);
    tx_set_link(0);
    sv_mic_tx_link_reset(&s_link);
    advance(50);
    tx_set_link(1);
    finish_effect(before, 1);
    assert(s_link.reply.transaction == 1);
    check_preset(2);

    /* X08. Check all 25 receipts, terminal states and GO counts separately. */
    for (unsigned round = 0; round < 5; ++round) {
        for (unsigned preset = 1; preset <= 4; ++preset) {
            check_preset(preset);
        }
        before = tx_pulses();
        send_custom(&s_triple, 1);
        finish_effect(before, 3);
    }
    assert(tx_saves() == 2);
    check_custom_recovery();
}
