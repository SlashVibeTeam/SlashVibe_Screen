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
- [Factory provisioning and Recovery](../docs/development/factory_flash_recovery.md)
  describes provisioning and recovery verification.
- Run `sh tests/host/dashboard_commands/run.sh` with a C11 compiler and
  pthreads. It exercises concurrent submissions, timeout cancellation, and
  display sessions. It also verifies that `UI TASK LIST` obtains rows and
  state from one capture, and that reconnects reject stale list and animation
  query results.
- Run `python3 tests/host/cdc_reconnect/run.py` and
  `python3 tests/host/recovery_rx/run.py` for CDC reconnect coverage. The
  application test exercises FIFO reads and partial Pigweed HDLC frames
  across connection generations. The Recovery test covers the first frame,
  overflow, and the forwarding budget per poll.
- Run `sh tests/host/recording_cues/run.sh` to verify dictation-round
  deduplication on address 1 and PCM worker behavior during microphone
  activity, output contention, OTA, and generation changes.
- Run `sh tests/host/settings/run.sh` to verify settings serialization, boot
  defaults, storage errors, revision conflicts, hardware rollback, and
  background retry.

## Maintainer checks

These checks require the local tools under `creator_tools/device/`.

- [BOOT button sampling](test_boot_button_sampling.ps1) also requires Windows,
  a V6 device, and a serial connection.
- On macOS or Linux, run `python tests/host/test_cdc_port_lease.py` in the
  ESP-IDF Python environment. It checks serial lease retention across
  repeated acquisition using temporary lock files and subprocesses.
