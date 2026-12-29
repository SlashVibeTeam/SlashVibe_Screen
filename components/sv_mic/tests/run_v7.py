#!/usr/bin/env python3
"""Run the P4 host tests. Supply both V7 source roots for offline RX/TX loopback."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile


TESTS = Path(__file__).resolve().parent
MIC = TESTS.parent
COMPONENTS = MIC.parent
CONTROL = COMPONENTS / "slashvibe_mic_control"
TX_USB = COMPONENTS / "slashvibe_tx_usb_maintenance"
WIRE = COMPONENTS / "slashvibe_wire"
DEBUG = COMPONENTS / "debug"
BSP = COMPONENTS / "bsp"
UAC = COMPONENTS / "usb_device_uac"


def run_host_tests(out):
    cc = os.environ.get("HOST_CC", "cc")

    def check(name, test, sources, includes, *, v7=True, flags=()):
        print(f"Running {name}", flush=True)
        binary = out / name
        subprocess.run([
            cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-g", "-fno-omit-frame-pointer",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            f"-DCONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL={int(v7)}",
            *flags, *(f"-I{path}" for path in includes), test, *sources, "-lm", "-o", binary,
        ], cwd=out, check=True, timeout=60)
        subprocess.run([binary], cwd=out, check=True, timeout=10)

    # Disable the device USB worker while exercising the production command
    # dispatcher, channel codecs and pairing coordinator.
    (out / "sdkconfig.h").touch()
    # Hold the board constant in the last two cases to test Hall and shipping independently.
    for name, v7, hall, shipping, log in (
        ("v6", False, 1, 1, 0),
        ("v7", True, 0, 0, 0),
        ("v7_log", True, 0, 0, 1),
        ("hall_only", True, 1, 0, 0),
        ("shipping_only", True, 0, 1, 0),
    ):
        check(f"{name}_pair", TESTS / "v7_pair_test.c", [
            MIC / "src/pairing/slashvibe_ac710_pair.c",
            TX_USB / "slashvibe_aw_uart_v1.c",
            TX_USB / "slashvibe_tx_usb_session.c",
            WIRE / "slashvibe_wire.c",
            BSP / "src/mic_tx_usb/runtime.c",
            DEBUG / "src/commands/device/slashvibe_tx_usb_command.c",
            DEBUG / "src/commands/help/slashvibe_command_catalog.c",
        ], [
            out, COMPONENTS.parent / "tests/host/dashboard_commands/stubs",
            MIC / "private", MIC / "include", WIRE / "include", TX_USB / "include",
            BSP / "include", DEBUG / "include",
        ], v7=v7, flags=[
            "-DESP_ERR_NOT_SUPPORTED=0x106",
            f"-DCONFIG_SLASHVIBE_TX_HALL={hall}",
            f"-DCONFIG_SLASHVIBE_TX_USB_SHIPPING={shipping}",
            f"-DCONFIG_SLASHVIBE_TX_USB_LOG_READ={log}",
        ])

    check("v7_i2s_window", TESTS / "v7_i2s_window_test.c", [MIC / "src/audio/i2s_window.c"],
          [MIC / "private", MIC / "include", COMPONENTS.parent / "tests/host/dashboard_commands/stubs"])
    stubs = COMPONENTS.parent / "tests/host/dashboard_commands/stubs"
    (out / "esp_timer.h").write_text("#include <stdint.h>\nint64_t esp_timer_get_time(void);\n")
    check("pcm_reader", TESTS / "pcm_reader_test.c", [
        MIC / "src/audio/uac_pcm_reader.c", CONTROL / "slashvibe_mic_control_state.c",
    ], [out, MIC / "private", MIC / "include", CONTROL / "include",
        COMPONENTS / "sv_input/include", WIRE / "include", stubs])
    check("clock_control", UAC / "tests/clock_control_test.c", [], [UAC / "tusb_uac"])
    check("speaker_ring", UAC / "tests/speaker_ring_test.c", [], [UAC / "tusb_uac"])
    check("speaker_route", UAC / "tests/speaker_route_test.c",
          [MIC / "src/audio/uac_speaker_batch.c"], [stubs, BSP / "include", UAC, MIC / "private"])
    hostlink = COMPONENTS / "sv_hostlink"
    commands = DEBUG / "src/commands/hostlink"
    check("audio_diagnostics", DEBUG / "tests/audio_diagnostics_test.c", [
        commands / "slashvibe_hostlink_command.c", commands / "slashvibe_hostlink_command_output.c",
        hostlink / "src/slashvibe_hostlink_types.c",
    ], [stubs, DEBUG / "include", hostlink / "include"])
    aux = CONTROL / "sv_ac710_aux.c"
    wire_sources = [CONTROL / "slashvibe_mic_control_protocol.c",
                    CONTROL / "slashvibe_ac710_power.c", WIRE / "slashvibe_wire.c"]
    wire_includes = [CONTROL / "include", WIRE / "include"]
    check("v7_aux", CONTROL / "tests/v7_aux_test.c", [aux], [CONTROL / "include"])
    check("v7_wire", CONTROL / "tests/v7_wire_test.c", wire_sources, wire_includes)
    check("tx_control_link", TESTS / "tx_control_link_test.c",
          [MIC / "src/device/tx_control_link.c", aux, *wire_sources],
          [MIC / "private", MIC / "include", *wire_includes])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rx", type=Path, help="V7 receiver source root")
    parser.add_argument("--tx", type=Path, help="V7 transmitter source root")
    args = parser.parse_args()
    if (args.rx is None) != (args.tx is None):
        parser.error("Specify --rx and --tx together")

    with tempfile.TemporaryDirectory(prefix="sv_v7_tests_") as tmp:
        run_host_tests(Path(tmp))
    subprocess.run([sys.executable, "-B", BSP / "tests/run_tx_usb_worker.py"],
                   check=True, timeout=150)
    if args.rx is not None:
        subprocess.run([
            sys.executable, "-B", TESTS / "v7_peer_loopback.py",
            "--rx", args.rx, "--tx", args.tx,
        ], check=True, timeout=240)
    print("P4 host tests passed")


if __name__ == "__main__":
    main()
