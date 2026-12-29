#!/usr/bin/env python3
"""Run offline loopback with production P4, RX and TX code from the V7 source trees."""

import argparse
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile


COMPONENTS = Path(__file__).resolve().parents[2]
APP = Path("SDK/apps/wireless_mic")

# Import RX in a separate interpreter because both SDKs define test_pairing_runtime.
RX_SOURCE = """
from test_rx_uart_review_runtime import production_relay
from test_pairing_runtime import APP, function
print(production_relay())
power = (APP / 'mode/bt/le_audio/big/sv_power_relay.c').read_text(encoding='utf-8')
print(function(power, 'sv_power_receive_handler').replace('int *argv', 'intptr_t *argv'))
"""

RX_ADAPTER = r"""
extern void p4_receive(const u8 *wire, int size);

void rx_power(const void *packet, int size)
{
    u8 *copy = malloc(size);
    memcpy(copy, packet, size);
    intptr_t args[] = {WIRELESS_SYNC_CALL_RX, (intptr_t)copy, size};
    sv_power_receive_handler(WIRELESS_TX_DEV1, 3, args);
}

void rx_start(void)
{
    start();
#ifdef SV_HAPTIC_CUSTOM_SIZE
    startTx();
#endif
}

void rx_send(const u8 *wire, int size, const u8 *payload, u16 length)
{
    int before = tx_calls;
#ifdef SV_HAPTIC_CUSTOM_SIZE
    sendCommand(wire, size, payload, length, 0);
#else
    assert(length == 4);
    sendCommand(wire, size, 0);
#endif
    assert(tx_calls == before + 1);
    p4_receive(last_uart_wire, last_tx_len);
}

#ifdef SV_HAPTIC_CUSTOM_SIZE
extern void tx_expect_silence(const u8 *data, u16 length);

/* The P4 encoder rejects these opcode/length combinations. Inject at the
 * RX codec boundary and prove the production relay delivers them unchanged. */
void rx_wrong_length(u16 sequence, const u8 *data, u16 length)
{
    u8 wire[SV_UART_WIRE_MAX_SIZE];
    int size = sv_uart_frame_encode(SV_UART_CHANNEL_HAPTIC, sequence, data, length,
                                    wire, sizeof(wire));
    int before = forwarded;
    assert(size > 0);
    deliver(wire, size);
    drain_one();
    assert(forwarded == before + 1 && last_rf_uuid == SV_HAPTIC_UUID);
    assert(last_rf_len == length && !memcmp(last_rf_data, data, length));
    tx_expect_silence(last_rf_data, last_rf_len);
}
#endif

void rx_tick(void)
{
    int before = tx_calls;
#ifdef SV_HAPTIC_CUSTOM_SIZE
    stepTx(0, NULL, 0);
#else
    stepTx(0, NULL);
#endif
    if (tx_calls != before) {
        assert(tx_calls == before + 1);
        p4_receive(last_uart_wire, last_tx_len);
    }
}
"""

# Reuse the TX IMU, haptic and LED harness. For power tests, stub only
# battery readings, timer configuration and radio transport.
TX_POWER = r"""
extern void rx_power(const void *packet, int size);
static u8 sv_power_link_connected = 1;
static struct sv_power_state sv_power_status = {
    .voltage_mv = 3700, .percent = 55, .flags = SV_POWER_FLAG_MEASUREMENT_VALID,
};
static u8 minutes = 15;

static u8 sv_controller_v4_inactivity_timeout_get(void)
{
    return minutes;
}

static int sv_controller_v4_inactivity_timeout_set(u8 value, u8 persist)
{
    assert(persist == 1);
    minutes = value;
    return 0;
}

static int send_power(u8 uuid, void *data, u16 len, u8 peer)
{
    assert(uuid == SV_POWER_CUSTOM_UUID && peer == WIRELESS_RX_DEV1 && len == 4);
    rx_power(data, len);
    return len;
}

#define TCFG_SV_CONTROLLER_V4_ENABLE 1
#define wireless_custom_data_send_to_sibling send_power
"""

TX_ADAPTER = r"""
#ifdef SV_HAPTIC_CUSTOM_SIZE
void checkEffects(void)
{
    assert(ledWrites == 1 && ledEnabled);
    assert(goWrites == 1 && resetAsserted && !nextTimer());
    assert(vmWrites == 0 && svHapticIsEnabled());
}

void tx_expect_silence(const u8 *data, u16 length)
{
    int before = motorReplies;
    u8 *copy = malloc(length);
    assert(copy);
    memcpy(copy, data, length);
    intptr_t args[] = {WIRELESS_SYNC_CALL_RX, (intptr_t)copy, length};
    sv_haptic_data.func(7, 3, args);
    assert(motorReplies == before && !hapticControl.replyPending);
}

void tx_set_link(int connected)
{
    linkReady = connected;
    sv_control_link_state(connected);
    if (!connected) {
        svAuxControlStop(0);
    }
}

unsigned tx_pulses(void)
{
    return goWrites;
}

unsigned tx_check_idle(void)
{
    assert(resetAsserted && !nextTimer() && svHapticGetState() == SV_HAPTIC_IDLE);
    /* The TX fixture has 32 one-shot timer slots. Recycle only once quiescent. */
    lastTimer = 0;
    return registers[0x1c];
}

unsigned tx_saves(void)
{
    return vmWrites;
}

void stepTx(u8 uuid, const u8 *command, u16 length)
{
    if (uuid != SV_POWER_CUSTOM_UUID) {
        step_aux(uuid, command, length);
        return;
    }
    assert(length == 4);
#else
void stepTx(u8 uuid, const u8 *command)
{
    if (uuid != SV_POWER_CUSTOM_UUID) {
        step_aux(uuid, command);
        return;
    }
#endif
    u8 *copy = malloc(4);
    memcpy(copy, command, 4);
    intptr_t args[] = {WIRELESS_SYNC_CALL_RX, (intptr_t)copy, 4};
    sv_power_receive_handler(7, 3, args);
}
"""

P4 = r"""
#include "tx_control_link.h"
#include "slashvibe_mic_control_protocol.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

extern void rx_start(void);
extern void rx_send(const uint8_t *wire, int size, const uint8_t *payload, uint16_t length);
extern void rx_tick(void);
extern void checkEffects(void);

static slashvibe_mic_uart_protocol_t s_parser;
static sv_mic_tx_link_t s_link;
static uint16_t s_tx[SLASHVIBE_MIC_UART_CHANNEL_MAX + 1];
static uint16_t s_rx[SLASHVIBE_MIC_UART_CHANNEL_MAX + 1];
static uint32_t s_now, s_samples, s_controls;
static uint8_t s_drop_channel, s_drop_action;
static bool s_battery_received;
static uint8_t s_haptic_reply[4];

static void receive_frame(const slashvibe_mic_uart_frame_t *frame, void *context)
{
    (void)context;
    uint8_t ch = frame->channel;
    assert(ch >= 1 && ch <= SLASHVIBE_MIC_UART_CHANNEL_MAX);
    assert(frame->sequence == ++s_rx[ch]);
    const uint8_t *data = frame->payload;
    if (ch == SV_AC710_AUX_HAPTIC) {
        assert(frame->payload_length == sizeof(s_haptic_reply));
        memcpy(s_haptic_reply, data, sizeof(s_haptic_reply));
    }
    if (ch == SLASHVIBE_MIC_UART_CHANNEL_POWER) {
        slashvibe_ac710_power_t power;
        assert(slashvibe_ac710_power_decode_v7(data, frame->payload_length, &power));
        if (power.kind == 2) {
            assert(power.sequence == s_link.token && power.measurement_valid && power.percent == 55);
            s_battery_received = true;
        }
        sv_mic_tx_link_power(&s_link, &power);
    } else if (ch == s_drop_channel && data[0] == s_drop_action) {
        s_drop_channel = 0;
    } else {
        sv_mic_tx_link_receive(&s_link, ch, data, frame->payload_length, s_now);
    }
    if (frame->payload_length == SV_AC710_AUX_SAMPLE_SIZE) {
        const sv_mic_imu_snapshot_t sample = sv_mic_imu_snapshot(&s_link, s_now);
        ++s_samples;
        assert(ch == SV_AC710_AUX_IMU && sample.received == s_samples && sample.gaps == 0);
        assert(sample.stamp.freshness == SV_MIC_FRESH && sample.stream_generation == 42);
        assert(sample.axes.ax == -25 && sample.axes.ay == 150 && sample.axes.az == 985);
        if (s_samples <= 257) {
            assert(sample.axes.sequence == (uint8_t)s_samples);
            assert(sample.axes.gx == 100 && sample.axes.gy == -250 && sample.axes.gz == 330);
        } else {
            assert(sample.axes.sequence == 102);
            assert(sample.axes.gx == 0 && sample.axes.gy == 0 && sample.axes.gz == 0);
        }
    } else {
        ++s_controls;
    }
}

void p4_receive(const uint8_t *wire, int size)
{
    assert(size > 3);
    unsigned before = s_parser.counters.valid_records;
    slashvibe_mic_uart_protocol_feed(&s_parser, wire, 3, receive_frame, NULL);
    assert(s_parser.counters.valid_records == before);
    slashvibe_mic_uart_protocol_feed(&s_parser, wire + 3, size - 3, receive_frame, NULL);
    assert(s_parser.counters.valid_records == before + 1);
}

static void advance(unsigned ticks)
{
    for (unsigned i = 0; i < ticks; ++i) {
        s_now += 20;
        rx_tick();
    }
}

static void send_request(uint8_t ch, const uint8_t *payload, uint16_t length)
{
    uint8_t wire[SLASHVIBE_MIC_UART_MAX_WIRE_RECORD];
    size_t size;
    s_tx[ch] = slashvibe_mic_uart_sequence_next(s_tx[ch]);
    assert(slashvibe_mic_uart_encode_v7_frame(ch, s_tx[ch], payload, length, wire,
                                              sizeof(wire), &size));
    rx_send(wire, (int)size, payload, length);
}

static void request(uint8_t action, uint8_t arg, uint16_t expected)
{
    assert(sv_mic_tx_link_begin(&s_link, action, arg, 42));
    const uint8_t ch = s_link.channel;
    uint8_t previous[4] = {0};
    for (unsigned i = 0; i < 3 && !s_link.done; ++i) {
        uint8_t payload[4];
        if (previous[0] == action) {
            assert(sv_mic_tx_link_poll(&s_link, s_now, payload) == SV_AC710_AUX_WAIT);
            advance(13);
        }
        assert(sv_mic_tx_link_poll(&s_link, s_now, payload) == SV_AC710_AUX_SEND);
        if (previous[0] == action) {
            assert(memcmp(previous, payload, sizeof(previous)) == 0);
        }
        memcpy(previous, payload, sizeof(previous));
        send_request(ch, payload, sizeof(payload));
    }
    assert(s_link.done && s_link.reply.value == expected);
    bool error = expected == SV_AC710_AUX_BUSY || expected == SV_AC710_AUX_DISABLED;
    assert(s_link.reply.error == (error ? expected : 0));
    sv_mic_tx_link_end(&s_link);
}

#ifdef SV_TEST_CUSTOM_HAPTIC
#include "v7_peer_haptic.h"
#endif

int main(void)
{
    rx_start();
    slashvibe_mic_uart_protocol_init_v7(&s_parser);
    sv_mic_tx_link_reset(&s_link);
    request(SV_MIC_TX_PING, 0, 0);
    request(SV_MIC_TX_BATTERY, 0, 55);
    assert(s_battery_received && s_link.reply.flags == 1);
    request(SV_MIC_TX_VOLTAGE, 0, 3700);
    request(SV_MIC_TX_INACTIVITY_GET, 0, 15);
    request(SV_MIC_TX_INACTIVITY_SET, 10, 10);
    request(SV_MIC_TX_INACTIVITY_GET, 0, 10);
    s_drop_channel = SV_AC710_AUX_LED;
    s_drop_action = SV_AC710_AUX_LED_SET;
    request(SV_AC710_AUX_LED_SET, 1, 0x11);
    assert(!s_drop_channel && s_link.reply.transaction == 1);
    sv_mic_tx_link_reset(&s_link);
    request(SV_AC710_AUX_LED_GET, 0, 0x11);
    assert(s_link.reply.transaction == 2);
    request(SV_AC710_AUX_IMU_OPEN_STREAM, 0, 1);
#ifdef SV_TEST_CUSTOM_HAPTIC
    advance(7); /* The updated TX discards three warmup pairs. */
#else
    advance(5);
#endif
    s_drop_channel = SV_AC710_AUX_HAPTIC;
    s_drop_action = SV_AC710_AUX_HAPTIC_PLAY;
    /* The motor already ran. A radio reconnect may have occurred while P4
     * waited for the lost reply, so query the result without replaying it. */
    assert(sv_mic_tx_link_begin(&s_link, SV_AC710_AUX_HAPTIC_PLAY, 1, 42));
    uint8_t play[4];
    for (int i = 0; i < 2; ++i) {
        assert(sv_mic_tx_link_poll(&s_link, s_now, play) == SV_AC710_AUX_SEND);
        assert(play[0] == (i ? SV_AC710_AUX_HAPTIC_PLAY : SV_AC710_AUX_GET_CURSOR));
        send_request(SV_AC710_AUX_HAPTIC, play, sizeof(play));
    }
    assert(!s_drop_channel && !s_link.done);
    advance(13);
    assert(sv_mic_tx_link_poll(&s_link, s_now, play) == SV_AC710_AUX_TIMEOUT);
    sv_mic_tx_link_end(&s_link);
    request(SV_AC710_AUX_HAPTIC_GET_STATE, 0, 0x10);
    request(SV_AC710_AUX_HAPTIC_STOP, 0, 0);
    advance(243);
    assert(s_samples == 257);
    request(SV_AC710_AUX_IMU_GET_STREAM, 0, 0x12);
    request(SV_AC710_AUX_IMU_RECALIBRATE, 0, 1);
    advance(25);
    request(SV_AC710_AUX_HAPTIC_PLAY, 1, SV_AC710_AUX_BUSY);
    advance(25);
    request(SV_AC710_AUX_IMU_GET_CALIBRATION, 0, 50);
    advance(50);
    request(SV_AC710_AUX_IMU_GET_CALIBRATION, 0, 100);
    advance(1);
    assert(s_samples == 258);
    request(SV_AC710_AUX_IMU_START_CALIBRATION, 0, 0);
    request(SV_AC710_AUX_IMU_CANCEL_CALIBRATION, 0, 0);
    request(SV_AC710_AUX_IMU_CLOSE_STREAM, 0, 0);
    advance(10);
    request(SV_AC710_AUX_IMU_GET_STREAM, 0, 0x10);
    assert(s_controls == 27 && s_samples == 258 && !s_link.sample.stream_generation);
    uint16_t imu_cursor = s_link.reply.transaction;
    request(SV_AC710_AUX_GET_CURSOR, SV_AC710_AUX_LED, 2);
    request(SV_AC710_AUX_GET_CURSOR, SV_AC710_AUX_IMU, imu_cursor);
    request(SV_AC710_AUX_GET_CURSOR, SV_AC710_AUX_HAPTIC, 4);
    assert(s_controls == 30);
    checkEffects();
#ifdef SV_TEST_CUSTOM_HAPTIC
    check_haptic_cases();
#endif
    printf("P4/RX/TX PASS %u replies, %u IMU samples\n", s_controls, s_samples);
    return 0;
}
"""


# IMU-only checks use the production peer codecs and four-byte commands
# independently of the channel 6 extensions.
RX_IMU = r"""
extern void startTx(void);
extern void stepTx(u8 uuid, const u8 *command, u16 length);
extern void p4_receive(const u8 *wire, int size);
void rx_start(void) { start(); startTx(); }
void toRx(u8 uuid, const u8 *data, int length)
{
    assert(uuid == sv_uart_imu_data.uuid);
    u8 *copy = malloc(length);
    assert(copy);
    memcpy(copy, data, length);
    intptr_t args[] = {WIRELESS_SYNC_CALL_RX, (intptr_t)copy, length};
    int before = tx_calls;
    sv_uart_imu_data.func(WIRELESS_TX_DEV1, 3, args);
    assert(tx_calls == before + 1);
    p4_receive(last_uart_wire, last_tx_len);
}
void rx_send(const u8 *wire, int size, const u8 *payload, u16 length)
{
    assert(length == SV_IMU_CONTROL_SIZE);
    int before = forwarded;
    deliver(wire, 3);
    drain_one();
    assert(forwarded == before);
    deliver(wire + 3, size - 3);
    drain_one();
    assert(forwarded == before + 1 && last_rf_uuid == SV_IMU_UUID);
    assert(!memcmp(last_rf_data, payload, length));
    stepTx(last_rf_uuid, last_rf_data, length);
}
void rx_tick(void) { stepTx(0, NULL, 0); }
"""

IMU_MAIN = r"""
int main(void)
{
    rx_start();
    slashvibe_mic_uart_protocol_init_v7(&s_parser);
    sv_mic_tx_link_reset(&s_link);
    request(SV_AC710_AUX_IMU_OPEN_STREAM, 0, 1);
    advance(263);
    assert(s_samples == 257 && s_link.sample.has_previous);
    assert(s_link.sample.previous.sequence == 0 && s_link.sample.axes.sequence == 1);
    request(SV_AC710_AUX_IMU_GET_STREAM, 0, 0x12);
    request(SV_AC710_AUX_IMU_RECALIBRATE, 0, 1);
    advance(50);
    request(SV_AC710_AUX_IMU_GET_CALIBRATION, 0, 50);
    advance(50);
    request(SV_AC710_AUX_IMU_GET_CALIBRATION, 0, 100);
    advance(1);
    assert(s_samples == 258 && !s_link.sample.has_previous);
    request(SV_AC710_AUX_IMU_CLOSE_STREAM, 0, 0);
    advance(10);
    request(SV_AC710_AUX_IMU_GET_STREAM, 0, 0x10);
    assert(s_samples == 258 && !s_link.sample.stream_generation);
    printf("P4/RX/TX IMU-only PASS %u replies, %u samples (no channel 6)\n",
           s_controls, s_samples);
    return 0;
}
"""


def peer_sources(rx, tx, imu_only=False):
    relay = subprocess.check_output([sys.executable, "-B", "-c", RX_SOURCE],
                                    cwd=rx / "tests", encoding="utf-8", timeout=15)
    harness = runpy.run_path(str(tx / "tests/imu/uart_loopback.py"))
    from test_pairing_runtime import function
    from test_tx_broadcast_business_gate_runtime import header

    rx_link, main, _ = harness["RX_LINK"].partition("int main(void)")
    if not main:
        raise ValueError("The RX_LINK entry point in the TX loopback harness has changed")
    tx_link = harness["TX_LINK"]
    custom = "SV_HAPTIC_CUSTOM_SIZE" in header("sv_haptic_protocol.h")
    if imu_only:
        return relay + RX_IMU, harness["production_stream"]() + tx_link, False
    rx_header = (rx / APP / "include/sv_haptic_protocol.h").read_text(encoding="utf-8")
    if custom != ("SV_HAPTIC_CUSTOM_SIZE" in rx_header):
        raise ValueError("TX and RX use different channel 6 custom playback protocols")
    if custom:
        # Verify playback counts for the P4 sequence instead of the TX self-test order.
        tx_link, marker, _ = tx_link.partition("void checkEffects(void)")
        if not marker:
            raise ValueError("The checkEffects entry point in the TX loopback harness has changed")
    power = (tx / APP / "message/adapter/sv_power_manager.c").read_text(encoding="utf-8")
    state = re.search(r"struct sv_power_state \{.*?\n\};", power, re.S).group()
    functions = [function(power, name).replace("int *argv", "intptr_t *argv")
                 for name in ("sv_power_send", "sv_power_send_voltage",
                              "sv_power_send_inactivity", "sv_power_receive_handler")]
    tx_source = "\n".join([harness["production_stream"](), "#define stepTx step_aux",
                           tx_link, "#undef stepTx", header("sv_power_manager.h"),
                           state, TX_POWER, *functions, TX_ADAPTER])
    return relay + rx_link + RX_ADAPTER, tx_source, custom


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rx", required=True, type=Path)
    parser.add_argument("--tx", required=True, type=Path)
    parser.add_argument("--imu-only", action="store_true",
                        help="Exercise only the V7 six-axis IMU channel")
    args = parser.parse_args()
    sys.dont_write_bytecode = True
    rx, tx = args.rx.resolve(), args.tx.resolve()
    rx_source, tx_source, custom = peer_sources(rx, tx, args.imu_only)
    cc = os.environ.get("HOST_CC", "cc")
    mic = COMPONENTS / "sv_mic"
    control = COMPONENTS / "slashvibe_mic_control"
    wire = COMPONENTS / "slashvibe_wire"
    with tempfile.TemporaryDirectory(prefix="sv_v7_peer_") as tmp:
        for name, root, source in (("rx", rx, rx_source), ("tx", tx, tx_source)):
            Path(tmp, name + ".c").write_text(source, encoding="utf-8")
            subprocess.run([cc, "-std=c11", "-I", root / APP / "include", "-c", name + ".c"],
                           cwd=tmp, check=True, timeout=60)
        prefix = "#define SV_TEST_CUSTOM_HAPTIC 1\n" if custom else ""
        program = P4.partition("int main(void)")[0] + IMU_MAIN if args.imu_only else prefix + P4
        Path(tmp, "p4.c").write_text(program, encoding="utf-8")
        binary = Path(tmp, "loopback")
        subprocess.run([
            cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", mic / "private",
            "-I", mic / "include", "-I", mic / "tests", "-I", control / "include",
            "-I", wire / "include",
            "p4.c", "rx.o", "tx.o", mic / "src/device/tx_control_link.c", control / "sv_ac710_aux.c",
            control / "slashvibe_mic_control_protocol.c", control / "slashvibe_ac710_power.c",
            wire / "slashvibe_wire.c", "-o", binary,
        ], cwd=tmp, check=True, timeout=60)
        output = subprocess.check_output([binary], cwd=tmp, encoding="ascii", timeout=10)
        print(output.splitlines()[-1])


if __name__ == "__main__":
    main()
