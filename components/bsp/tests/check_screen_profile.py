#!/usr/bin/env python3
"""Check a Screen build's pinout, silicon revisions and dual-slot layout offline."""

import argparse
import hashlib
import json
from pathlib import Path
import struct


# From the P4 side, TX connects to AW_UART_RX. I2S inputs are DATA, LRCK and SCLK.
# See U1 on SCH_screen_v7 and CN2 on SCH_pogo_v7 in docs/hardware/screen_v7.md.
PINS = {
    # GPIO name                    V6  V7
    "BOARD_LED":                  (44,  1),
    "MAIN_LCD_BL":                (22, 23),
    "MAIN_LCD_RST":               (21, 24),
    "POGO_EN":                    (25, 32),
    "POGO_FAULT":                 (24, 33),
    "POWER_AMP_EN":               (32, 30),
    "SPEAKER_I2S_SDATA":          (29, 25),
    "SPEAKER_I2S_BCLK":           (30, 28),
    "SPEAKER_I2S_LRCLK":          (31, 29),
    "AW_UART_TX":                 (10, 39),
    "AW_UART_RX":                 (11, 40),
    "AW_I2S_DATA":                (12, 41),
    "AW_I2S_LRCK":                (13, 42),
    "AW_I2S_SCLK":                (14, 43),
}
TABLE_SHA256 = "dd46f8c28cfa1d5383f756166531fd25f1d62ae55772b3f506ab6d6764aa3da3"


def check(board, build):
    index = ("v6", "v7").index(board)
    profile = f"real_{board}_boe_3_97_no_small"
    revisions = ((1, 199), (301, 399))[index]
    config = json.loads((build / "config/sdkconfig.json").read_text())
    expected = {
        "IDF_TARGET": "esp32p4",
        "SLASHVIBE_BOARD_PROFILE_NAME": profile,
        "SLASHVIBE_BOARD_SCREEN_P4": True,
        "SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL": board == "v6",
        "SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL": board == "v7",
        "SLASHVIBE_BOARD_LED_ACTIVE_LOW": True,
        "SLASHVIBE_MAIN_LCD_BL_EN_GPIO": -1,
        "SLASHVIBE_MAIN_LCD_DSI_LDO_CHAN": 4,
        "SLASHVIBE_MAIN_LCD_RST_PROTECT_SHORT_TO_GND": False,
        "SLASHVIBE_MAIN_LCD_BOE_3_97": True,
        "SLASHVIBE_POWER_AMP_ACTIVE_HIGH": True,
        "SLASHVIBE_AW_UART_NUM": 1,
        "SLASHVIBE_AW_UART_BAUD_RATE": 1000000,
        "SLASHVIBE_AW_I2S_NUM": 0,
        "SLASHVIBE_SPEAKER_I2S_NUM": 1,
        "SLASHVIBE_POGO_POWER_ENABLE": True,
        "SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED": True,
        "SLASHVIBE_TX_USB_MAINTENANCE_ENABLE": True,
        "SLASHVIBE_TX_USB_AC710_COMPAT": True,
        "SLASHVIBE_MIC_AC710_COMPAT": True,
        "USJ_ENABLE_USB_SERIAL_JTAG": False,
        "ESP_CONSOLE_USB_SERIAL_JTAG": False,
        "ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG": False,
    }
    expected.update({f"SLASHVIBE_{key}_GPIO": pins[index] for key, pins in PINS.items()})
    for key, value in expected.items():
        if config.get(key) != value:
            raise ValueError(f"{board} {key}: expected {value}, got {config.get(key)}")

    # IDF omits disabled hidden booleans. Check each capability against both board configurations.
    for key, enabled in {
        "SLASHVIBE_TX_USB_SHIPPING": board == "v6",
        "SLASHVIBE_TX_HALL": board == "v6",
        "SLASHVIBE_MIC_TX_AUX": board == "v7",
    }.items():
        if config.get(key, False) is not enabled:
            raise ValueError(f"{board} {key}: expected {enabled}, got {config.get(key)}")

    table = (build / "partition_table/partition-table.bin").read_bytes()
    if hashlib.sha256(table).hexdigest() != TABLE_SHA256:
        raise ValueError(f"{board} partition table mismatch")
    for name in ("bootloader/bootloader.bin", "lvgl_demo_v9.bin"):
        image = (build / name).read_bytes()
        # Read chip_id, min_chip_rev_full and max_chip_rev_full from esp_image_header_t.
        chip, minimum, maximum = struct.unpack_from("<HxHH", image, 12)
        if chip != 0x12 or (minimum, maximum) != revisions:
            raise ValueError(f"{board} {name}: chip={chip:#x}, revisions={minimum}..{maximum}")
        if name == "lvgl_demo_v9.bin" and profile.encode("ascii") + b"\0" not in image:
            raise ValueError(f"App does not contain {profile}")
    print(f"{profile} GPIO, USB, TX capabilities, partition table and image headers passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board", choices=("v6", "v7"))
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    check(args.board, args.build)
