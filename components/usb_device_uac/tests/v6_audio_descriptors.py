#!/usr/bin/env python3
"""Validate the Screen UAC2 wire descriptors in a linked ESP-IDF firmware ELF."""

import argparse
from pathlib import Path

from elftools.elf.elffile import ELFFile


def symbol_bytes(elf, name):
    symbols = elf.get_section_by_name(".symtab").get_symbol_by_name(name)
    symbol, = symbols
    section = elf.get_section(symbol["st_shndx"])
    start = symbol["st_value"] - section["sh_addr"]
    return section.data()[start:start + symbol["st_size"]]


def parse_descriptors(raw):
    offset = 0
    while offset < len(raw):
        length = raw[offset]
        assert 2 <= length <= len(raw) - offset, (offset, length)
        yield raw[offset:offset + length]
        offset += length


def check_configuration(raw, high_speed, board="v6"):
    descriptors = list(parse_descriptors(raw))
    config = descriptors[0]
    assert config[1] == 0x02
    assert int.from_bytes(config[2:4], "little") == len(raw)

    interfaces = {}
    active = None
    for desc in descriptors[1:]:
        if desc[1] == 0x04:
            active = (desc[2], desc[3])
            interfaces[active] = []
        elif active is not None:
            interfaces[active].append(desc)

    # AudioControl contains the mic clock and the independently selectable speaker clock.
    ac = [d for d in interfaces[(2, 0)] if d[1] == 0x24]
    assert int.from_bytes(ac[0][6:8], "little") == sum(map(len, ac))
    assert {d[3]: tuple(d[4:6]) for d in ac if d[2] == 0x0A} == {
        0x04: (1, 5), 0x05: (3, 7),
    }
    terminals = {d[3]: d[7 if d[2] == 2 else 8] for d in ac if d[2] in (2, 3)}
    assert terminals == {0x01: 0x05, 0x03: 0x05, 0x11: 0x04, 0x13: 0x04}

    # The mic Feature Unit declares a read-write master mute and no channel controls.
    mic_unit, = [d for d in ac if d[2] == 0x06 and d[3] == 0x12]
    controls = mic_unit[5:-1]
    assert len(controls) >= 8 and len(controls) % 4 == 0
    assert controls[:4] == bytes((0x03, 0x00, 0x00, 0x00)) and not any(controls[4:])

    def check_stream(interface, terminal, endpoints):
        assert interfaces[(interface, 0)] == []
        stream = interfaces[(interface, 1)]
        general, pcm = [d for d in stream if d[1] == 0x24]
        assert (general[2], general[3], general[10]) == (1, terminal, 1)
        assert int.from_bytes(general[6:10], "little") == 1  # PCM
        assert tuple(pcm[2:]) == (2, 1, 2, 16)  # Type I S16
        assert {d[2]: (int.from_bytes(d[4:6], "little"), d[6])
                for d in stream if d[1] == 0x05} == endpoints

    one_ms = 4 if high_speed else 1
    out_interval = one_ms if board == "v7" else 1
    check_stream(3, 0x01, {0x03: (98, out_interval), 0x85: (4 if high_speed else 3, one_ms)})
    check_stream(4, 0x13, {0x84: (66, one_ms)})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--board", choices=("v6", "v7"), default="v6")
    args = parser.parse_args()
    with args.elf.open("rb") as firmware:
        elf = ELFFile(firmware)
        check_configuration(symbol_bytes(elf, "usb_fs_configuration_descriptor"), False, args.board)
        check_configuration(symbol_bytes(elf, "usb_hs_configuration_descriptor"), True, args.board)
    print(f"{args.board} UAC2: FS and HS clock routing, mic mute control, PCM formats "
          "and endpoint limits passed")
