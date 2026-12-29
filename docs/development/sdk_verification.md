# Verify an SDK release

## Software verification

Use a fresh checkout of the candidate revision. Record the repository,
commit, source state, operating system, ESP-IDF version, and board profile
with the results. Follow the [toolchain setup](../../README.md#development-setup-for-coding-agents)
to activate ESP-IDF v5.5.4.

1. Run `python tools/firmware/build.py --init-git-excludes` once in the
   checkout. Run `sh tools/verify_sdk.sh` on macOS or Linux with a host
   C11/C++20 toolchain, CMake, and Python 3.
2. Run `python tools/firmware/build.py`, then repeat with `--app recorder`
   and `--app task_reader`. The default profile is V7. Repeat with `--board v6`
   for V6 compatibility. [Check the board profile](../hardware/screen_v7.md#build-and-verify)
   and verify that each image fits the application slots.
   Preserve any output you need before switching applications because
   they share one build directory.
3. Follow the [application example](../../README.md#add-your-own-application)
   in an isolated checkout. Verify that `--app hello_screen` selects the
   new source and produces an application image. Record this as a local
   extension build with the intentional source changes.
4. Run the [Simulator](../../simulator/README.md) and open a Dashboard
   fixture. Run the [Markdown demo](../../tools/simulator/run_markdown_demo.sh)
   to verify text rendering. Keep captures in a temporary directory.

Before distribution, include the [SDK license](../../LICENSE) and
[third-party notices](../../THIRD_PARTY_NOTICES.md). Record the supported
host platforms and the exact companion app version and download or delivery
channel for device installation.

## Device verification

Use a clean candidate for the selected board. Confirm the target device,
serial connector, and partition layout before writing firmware. For V7, see
the [board-specific checks](../hardware/screen_v7.md#pin-assignments-and-connectors)
and [controller protocol](cross_device_protocol.md#v7-controller-commands).

### V6 installation and recovery

1. Use the [V6 ROM flashing guide](rom_flash_v6.md) on a blank developer
   board. Verify that the application boots in `ota_0`.
2. Verify standard reinstallation on a provisioned board, including
   preservation of pairing and settings. Verify reinstallation after both
   application slots become unusable on a designated test board.
3. Verify a normal A/B OTA and rollback in the compatible Mac app. Confirm
   the image identity, version, expected slots, and
   `OTA_HEALTH state=valid pending_verify=0`. Follow the
   [OTA lifecycle](ota.md#lifecycle) for interrupted updates.
4. Run the [hardware checks](../../tests/README.md), including display,
   optics, physical input, AW UART/I²S, audio, TX USB, and stability. Use the
   existing CDC owner.

Record the Mac app version, board profile, image identity, partitions, and
result with the test evidence. Mark V6 hardware checks `BLOCKED_V6` when a
V6 board or required connection is unavailable. Software results
cover builds and desktop behavior. Hardware qualification requires the
device results above.
