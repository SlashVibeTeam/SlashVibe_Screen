# Hardware and host verification

Run the public host suite with `sh tools/verify_sdk.sh` on macOS or Linux.
For a source-distribution check, see [SDK release verification](../docs/development/sdk_verification.md).

The following checks use a host C11 compiler
with AddressSanitizer and UndefinedBehaviorSanitizer.

- `python3 components/sv_mic/tests/run_v7.py` covers V6 and V7 pairing,
  audio clock control, speaker routing, I2S capture, IMU and haptic commands.
  It also runs the [TX USB worker tests](../components/bsp/tests/run_tx_usb_worker.py)
  for both boards, including disconnects, retry timing and control passthrough.
- `python3 components/sv_hostlink/tests/run_v7_ctl1.py` checks controller
  capabilities, wired requests, IMU event delivery and cleanup after a lost
  stream-open reply.
- `python3 components/sv_hostlink/tests/run_controller_ota.py` checks the TX
  and RX bridges, including timeout, reconnect, abort and the separate TX
  activity window for dock notifications.
- `python3 components/sv_ui_runtime/tests/run_ota_display.py` checks the
  verification screen, revision matching, stale progress and boot health.

After an ESP-IDF build has populated `managed_components`, run
`sh components/usb_device_uac/tests/tinyusb_host/run.sh` to verify the
patched TinyUSB audio transfers. See the [board checks](../docs/hardware/screen_v7.md)
for pin assignments, image revisions and partition verification.

For hardware checks covering display, RX, PCM, physical input, speaker, or POGO,
run `python tools/firmware/build.py --board v6 --smoke` with ESP-IDF `v5.5.4`.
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
  environment active, run `python components/usb_device_uac/tests/v6_audio_descriptors.py --board v7 .build/idf-v5.5.4-real-v7/lvgl_demo_v9.elf`
  to validate the linked full-speed and high-speed USB audio descriptors,
  including the SV Mic Feature Unit master mute control.
  Use `--board v6` and the V6 ELF for the V6 transfer intervals.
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
  abandonment, the 0x2E event bytes, and the row and overview model. The
  session fixture checks recording key ownership, suspend, rebind, retry,
  queue pressure and ordering against physical input reports. Run the
  [Simulator captures](../simulator/README.md#deterministic-captures-and-motion-demo)
  for keyboard confirmation in both views and the firmware input adapter.
- Run `sh tests/host/waiting_focus/run.sh` to verify which row of a Waiting
  question has the focus: the first option once it is fully visible, none for
  an approval, no focus from the geometry of the previous question, and no
  answer from a KEY2 pressed as the question was replaced.

## Maintainer checks

These checks require the local tools under `creator_tools/device/`.

- [BOOT button sampling](test_boot_button_sampling.ps1) also requires Windows,
  a V6 device, and a serial connection.
- On macOS or Linux, run `python tests/host/test_cdc_port_lease.py` in the
  ESP-IDF Python environment. It checks serial lease retention across
  repeated acquisition using temporary lock files and subprocesses.
