# Verify an SDK release

## Software verification

Use a fresh checkout of the candidate revision. Record the repository,
commit, source state, operating system, ESP-IDF version, and board profile
with the results. Follow the [toolchain setup](../../README.md#development-setup-for-coding-agents)
to activate ESP-IDF v5.5.4.

1. Run `python tools/firmware/build.py --init-git-excludes` once in the
   checkout. Run `sh tools/verify_sdk.sh` on macOS or Linux with a host
   C11/C++20 toolchain, CMake, and Python 3.
2. Run `python tools/firmware/build.py`, then repeat with `--app recorder`,
   `--app task_reader`, and `--recovery`. Verify that the normal and
   Recovery builds produce identical partition tables. Preserve the
   output for each application before switching because normal builds
   share one output directory.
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

Use the same clean candidate on the supported board. Confirm the target
device, serial connector, and partition layout before writing firmware.

1. Use the [blank-board guide](../../tools/firmware/flash_blank_board.md)
   on an erased developer board. Verify that the device boots as Recovery.
2. In the compatible SlashVibe Mac app, verify that Recovery is discovered
   and can install the local application image with its matching UI
   resource image when required. Confirm the application version, running
   and configured slots, and `OTA_HEALTH state=valid pending_verify=0`.
3. Repeat the OTA verification from a provisioned device. Use the
   [OTA lifecycle and reconciliation procedure](ota.md#lifecycle) for
   interrupted updates.
4. Run the [hardware checks](../../tests/README.md), including display and
   optics, physical input, AW UART/I2S, audio, TX USB, Recovery round
   trips, and stability. Use the existing CDC owner.

Record the Mac app version, board profile, image identity, partitions, and
result with the test evidence. Mark hardware checks `BLOCKED_V6` when a
supported board or required connection is unavailable. Software results
cover builds and desktop behavior. Hardware qualification requires the
device results above.
