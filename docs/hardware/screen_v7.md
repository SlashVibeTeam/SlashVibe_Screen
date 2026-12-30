# Screen V7 board profile

The default V7 profile is `real_v7_boe_3_97_no_small`.
V7 still requires on-device validation. The V6 smoke checks and installation
procedures apply to V6 hardware.

## Build and verify

Activate ESP-IDF `v5.5.4` and run the following commands from the SDK root.
The profile check reads the generated configuration, bootloader, partition table
and application image. It does not need a serial connection.

```sh
python tools/firmware/build.py
python components/bsp/tests/check_screen_profile.py v7 .build/idf-v5.5.4-real-v7
```

The V7 configuration log should include `Screen board: real_v7_boe_3_97_no_small`.
For a direct ESP-IDF build, use `idf.py -B .build/idf-v5.5.4-real-v7 build`.
CMake places `sdkconfig` in the build directory and loads the [V7 defaults](../../sdkconfig.defaults).
Keep a separate `SDKCONFIG` file per board if you override its location. The [BSP Kconfig](../../components/bsp/Kconfig)
selects the [V7 pinout](../../components/bsp/boards/v7/Kconfig.pins) or
[V6 pinout](../../components/bsp/boards/v6/Kconfig.pins) and sets the controller capabilities.

To build for V6, select the [V6 overrides](../../sdkconfig.defaults.v6) with
`--board v6` or pass `-D SV_BOARD=v6` to ESP-IDF in a separate build directory.

```sh
python tools/firmware/build.py --board v6
python components/bsp/tests/check_screen_profile.py v6 .build/idf-v5.5.4-real-v6
```

The V7 schematic specifies an ESP32-P4NRW32X at U1 with 32 MB of in-package
PSRAM. The profile sets the PSRAM clock to 200 MHz and requires chip revision
v3.1 through v3.99. Check the fitted chip marking or read the revision from the
device. V6 images target v0.1 through v1.99. Install only the image for the
identified board. Both profiles use the same 16 MiB flash layout, so the
partition digest alone cannot identify the board.
[Partition table](../../partitions.csv) · [Profile and OTA checks](../development/cross_device_protocol.md#transport-topology)

## Pin assignments and connectors

These assignments follow the 2026-12-15 review of both `SCH_screen_v7` sheets,
`SCH_pogo_v7`, `PCB_fpc_pogo_4p_v7` and `SCH_display_adapter_v7` in the
`slashvibe` hardware project. GPIO numbers and signal directions are relative to
the P4. U1 and U5 suffixes are package pin numbers.

| Signal | P4 GPIO | Connection and polarity |
| --- | --- | --- |
| Board LED | 1 | U1.1 to LED4, active low |
| Display backlight, reset | 23, 24 | U1.25 to TPS61169 CTRL, U1.52 to CN3.10. Active-high backlight PWM and active-low reset |
| Speaker DATA, BCLK, LRCLK, CTRL | 25, 28, 29, 30 | I2S1 master to NS4168, CTRL active high |
| POGO EN, FAULT | 32, 33 | U1.63 and U1.64 to TPS25221, EN active high and FAULT active low |
| POGO USB D−, D+ | 26, 27 | Full-speed USB host through R20 and R21 to CN4.3 and CN4.4 |
| UART1 TX, RX | 39, 40 | TX to AW_UART_RX at U5.6, RX from AW_UART_TX at U5.5 |
| I2S0 DATA, LRCK, SCLK | 41, 42, 43 | P4 receives from U5.4/PB11, U5.28/PA0 and U5.26/PA2 respectively |

The AC7106A drives the I2S clock and data lines. Screen receives both slots
and uses the left slot for mono capture. [RX audio diagnostics](../development/cross_device_protocol.md#v7-rx-audio-diagnostics)
USB Serial/JTAG is disabled on GPIO24/25. The Mac uses dedicated high-speed USB.
UART0 logging uses GPIO37/38.

The `SV-FPC4-1L` cable reverses the conductor order between ends B and A.
Screen CN4 pins 1, 2, 3 and 4 carry VBUS, GND, D− and D+ to POGO CN2 pins
4, 3, 2 and 1 respectively. CN2 connects straight through to CN1. Check cable
orientation and continuity before verifying power, FAULT shutdown and recovery,
TX enumeration and hot plugging.

The display adapter routes two DSI data lanes, clock and reset. The profile
reuses the 3.97-inch BOE ST7701S initialization table and LDO4 configuration.
Verify the fitted panel, cold start, reset, backlight, LED, UART control,
microphone, speaker, full-duplex USB audio and maintenance links on V7 hardware.
