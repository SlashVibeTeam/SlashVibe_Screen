# Hardware and host verification

Run the public host suite with `sh tools/verify_sdk.sh` on macOS or Linux.
For a source-distribution check, see [SDK release verification](../docs/development/sdk_verification.md).

For hardware checks covering display, RX, PCM, physical input, speaker, or POGO,
build the normal V6 firmware with ESP-IDF `v5.5.4` and `SV_V6_SMOKE=ON`.
Verify the firmware, board, and partition before forwarding requests and
replies through the existing CDC connection owner. The `all` selection covers
the five standard checks. Use `all_pogo` for all six. [Smoke test runner](run.py)

- [Screen, TX, and RX OTA](../docs/development/ota.md) describes hardware
  installation and verification of version, partitions, and health.
- [V6 ROM flashing](../docs/development/rom_flash_v6.md) covers provisioning, migration and reinstallation.
- Run `sh tests/host/dashboard_commands/run.sh` with a C11 compiler and
  pthreads. It exercises concurrent submissions, timeout cancellation, and
  display sessions. It also verifies that `UI TASK LIST` obtains rows and
  state from one capture, and that reconnects reject stale list and animation
  query results.
- Run `python3 tests/host/cdc_reconnect/run.py` to verify FIFO reads, partial
  Pigweed HDLC frames and stale requests across connection generations.
- Run `python3 tests/host/waiting_protocol/run.py` with AddressSanitizer and
  UndefinedBehaviorSanitizer support to check Waiting snapshots, action
  cancellation, key ownership and Other dictation against the
  [wire vectors](host/waiting_protocol/vectors.json). The
  [Simulator Waiting capture](../simulator/README.md#deterministic-captures-and-motion-demo)
  exercises the Dashboard interaction and layout.
- The host suite compiles and runs the [USB speaker ring test](../components/usb_device_uac/tests/speaker_ring_test.c)
  for overflow, wraparound and partial reads. With the ESP-IDF Python
  environment active, run `python components/usb_device_uac/tests/v6_audio_descriptors.py .build/idf-v5.5.4-real-v6/lvgl_demo_v9.elf`
  to validate the linked full-speed and high-speed USB audio descriptors,
  including the SV Mic Feature Unit master mute control.
- Run `sh tests/host/recording_cues/run.sh` to verify dictation-round
  deduplication on address 1 and PCM worker behavior during microphone
  activity, output contention, OTA, and generation changes.
- Run `sh tests/host/settings/run.sh` to verify settings serialization, boot
  defaults, storage errors, revision conflicts, hardware rollback, and
  background retry.
- Run `sh tests/host/host_platform/run.sh` to verify that 0x2B
  host-platform-v1 accepts macOS and Windows frames and rejects wrong
  lengths, versions, reserved bytes, and platform values.
- Run `sh tests/host/controller_dock/run.sh` to verify the controller dock
  state (unknown during POGO power faults and enumeration grace) and the
  `TX/status.dock.*` read and event bodies.
- Run `sh tests/host/plugin_switcher/run.sh` to verify plugin-switcher-v1:
  the 0x2C catalog and its rejections, 0x2D thumbnail assembly and
  abandonment, the 0x2E event bytes, and the row and overview model.

## Maintainer checks

These checks require the local tools under `creator_tools/device/`.

- [BOOT button sampling](test_boot_button_sampling.ps1) also requires Windows,
  a V6 device, and a serial connection.
- On macOS or Linux, run `python tests/host/test_cdc_port_lease.py` in the
  ESP-IDF Python environment. It checks serial lease retention across
  repeated acquisition using temporary lock files and subprocesses.
