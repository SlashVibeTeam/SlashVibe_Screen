"""Generate the firmware layout constants from the actual ESP-IDF table image."""
import hashlib
import struct
import sys
from pathlib import Path


def generate(table: bytes) -> str:
    if len(table) != 3072:
        raise ValueError("V6 requires a 3072-byte ESP-IDF partition table")

    entries = {}
    for magic, kind, subtype, offset, size, name, _ in struct.iter_unpack("<HBBII16sI", table):
        if magic == 0x50AA:
            entries[name.rstrip(b"\0").decode("ascii")] = (kind, subtype, offset, size)

    if set(entries) != {"nvs", "otadata", "phy_init", "ota_0", "ota_1"}:
        raise ValueError("unexpected V6 single-image partitions")
    ota_0 = entries["ota_0"]
    ota_1 = entries["ota_1"]
    if ota_0[:2] != (0, 0x10) or ota_1[:2] != (0, 0x11) or ota_0[3] != ota_1[3]:
        raise ValueError("V6 requires two App slots of equal capacity")

    digest = ", ".join(f"0x{byte:02x}" for byte in hashlib.sha256(table).digest())
    return (
        "/* Generated from partition-table.bin. */\n"
        "#pragma once\n"
        f"#define SV_V6_PARTITION_TABLE_LENGTH {len(table)}U\n"
        f"#define SV_V6_PARTITION_TABLE_SHA256 {{{digest}}}\n"
        f"#define SV_V6_APP_SLOT_SIZE 0x{ota_0[3]:X}U\n"
    )


if __name__ == "__main__":
    image, output = map(Path, sys.argv[1:])
    output.write_text(generate(image.read_bytes()), encoding="ascii")
