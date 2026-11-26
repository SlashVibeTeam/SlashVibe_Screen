# Screen, TX, and RX OTA

## Screen firmware and font updates

The Mac app initiates product updates. `CDCBoardTransport` owns the physical CDC connection shared by HostLink, settings synchronization, input, and Screen OTA. Screen uses HDLC address 2 for firmware identification and health queries and address 5 for write transactions.

Before using a locally built SDK image, confirm that your Mac app build can install that image, supports a combined application and UI resource update if needed, and reports image identity, partitions, and OTA health after reconnecting. For initial installation on a blank board, confirm that it can discover and update the device in Recovery. [Blank-board flashing guide](../../tools/firmware/flash_blank_board.md)

The standalone commands in this guide require the local maintainer toolset under `creator_tools/`. For diagnostics or recovery, `creator_tools/device/send_usb_ota.py` can acquire the port after every other CDC client has released it. The normal application releases streaming display ownership before OTA.

Standalone Recovery uses the same VID/PID with a minimal CDC configuration. The hello response on address 2 reports `recovery`. Query the application identity and partition to confirm `slashvibe_recovery` and `factory`. Perform Screen OTA on address 5 according to the advertised capabilities, then explicitly reboot on address 4 to start the new firmware.

[Recovery implementation](../../recovery/main/)

## Application and UI resource partitions

The 16 MiB layout uses 0.5 MiB for `factory`, 3 MiB for each application slot (`ota_0` and `ota_1`), 3.5 MiB for each corresponding resource slot (`ui_assets_0` and `ui_assets_1`), 2.375 MiB for `storage`, and 64 KiB for `ui_meta`.

The application selects the resource slot matching its running slot and validates the image checksum, file metadata, and `SVUI1/schema=1` manifest. Damaged or incompatible resources trigger a fallback to the built-in Latin fonts and allow startup to continue. Diagnostics report `SVHEALTH:UI_ASSETS state=<ready|degraded> reason=<reason> partition=<ui_assets_0|ui_assets_1>`. Resource health is independent of boot health. `degraded` indicates that CJK rendering has failed acceptance. Restoring compatible resources and rebooting returns the state to `ready`.

One coordinator handles combined application and font updates. It writes and verifies the resource image in the inactive slot paired with the target application. It then writes the application, checks its version, and activates it. [Resource OTA transactions and recovery](../../components/sv_ota/src/assets/usb_ui_assets_ota.c)

Query device capabilities and chunk length after connecting. The sender takes the smallest limit among the host configuration, the device capability, and the Screen DATA payload maximum of 512 bytes.

## Lifecycle

1. The app obtains exclusive OTA ownership and reads device identity, partition, and health.
2. The app validates the image descriptor. Production image versions use numeric `major.minor.patch`.
3. Screen receives BEGIN, erases the inactive partition, and opens it for writing.
4. Write DATA in offset order. Each frame ends with an ACK or an explicit error.
5. The app persists the activation journal before END. P4 checks image size and SHA-256, calls `esp_ota_end()`, records the attempt, and sets the boot partition. The sender matches ACK and DONE to this END.
6. On reboot, Screen disables the backlight and waits for the panel to go dark before calling `esp_restart()`. This hides the cyan DSI fallback during the restart interval.
7. After USB re-enumeration, the app performs hello again and reconciles using `diag.firmware.read` and `maint.ota.inspect`. For resource updates, also check the target slot binding and active resources.

After `0x83 DONE` on address 5, END ACK, or USB re-enumeration, confirm all of the following before reporting success.

- The application name, version, and ELF SHA-256 match the target image.
- The running and configured partitions both match the target slot.
- `health=valid` and `pending_verify=false`, corresponding to `OTA_HEALTH state=valid pending_verify=0`.

## Update UI and boot health

P4, TX, and RX share the update screen. The `0x85` capability response on HDLC address 5 advertises the UI with flag `0x10`. Command `0x70` changes only the display.

The Mac verifies that P4-to-TX USB/POGO is `READY` before processing targets in bundle order. It supplies waiting states, target indices, and results. Actual byte counts come from the local P4 OTA and TX/RX bridge replies. The communication worker publishes bounded snapshots to `display_lifecycle`, and the LVGL timer updates the page. The result remains visible for 5 seconds. After 125 seconds without an in-progress update, the UI restores the previous display and the firmware transactions continue according to their state.

On a `pending_verify` boot, the first visible frame displays `Checking update` and `Do not power off or disconnect USB`. The progress bar and percentage are hidden. The UI initializes behind the overlay, and input and the startup cue wait for local confirmation. After the boot gates are ready, the next 250 ms health sample invokes SDK confirmation. The 20-second boot deadline and rollback remain active. The LVGL timer removes the overlay after UI initialization and `state=valid pending_verify=0`. A Mac completion or clear message cannot remove it early. TX/RX updates can continue after confirmation.

## Unknown outcome

Power loss, USB disconnection, or app exit can leave the transaction at `outcomeUnknown`. Retain the activation journal, hold new OTA operations, and reconcile after reconnecting before making any decision about END.

- Firmware identity
- Running and configured partitions
- OTA health
- Write state, offset, and target partition in `0x82 STATUS` on address 5

Continue updates after reconciliation establishes a definite terminal state.

## Build and verification

Use ESP-IDF `v5.5.4` and `creator_tools/firmware/build_release_v6.sh` for the V6 release build. Verify on the target hardware with the exact Mac app build intended for release. Record the app build, SDK source identity, hardware profile, image SHA-256, old and new versions, partitions, reconnect, and final health. Include the first installation from Recovery and a normal update in the release evidence. Mark the hardware checks `BLOCKED_V6` if the board or connection is unavailable. [SDK firmware build](../../README.md#3-build-the-firmware) · [Hardware verification](../../tests/README.md)

## TX USB OTA

The path is Mac or PC, P4 CDC, P4 USB Host, POGO USB, and TX CDC. Send the update through the Mac app while it owns CDC. The engineering sender requires exclusive access after the app and serial terminals have closed.

```sh
python3 creator_tools/device/send_tx_usb_ota.py --port /dev/cu.usbmodemSLASHVIBE_11 --bin /path/to/image.bin --manifest /path/to/image.manifest.json
```

- Use the matching `sv-tx-usb-ota-v1` manifest for production images. Verify `AC710TX`, revision, image size, SHA-256, and CRC16 when present. The image limit is 1004 KiB. The `--revision` and `--product-id AC710TX` overrides are for engineering diagnostics.
- DATA is limited to 192 B. Verify `next_offset` on each packet. Use `--resume` only when QUERY returns RECEIVING (`0x03`) with a valid offset.
- After END, use QUERY within 90 seconds to confirm idle, offset 0, and a readable target revision for 12 consecutive seconds. After a timeout or disconnect, query first and retain the original transaction to avoid replaying END.
- Once TX is READY, use `SVDBG:TXUSB LOG` for logs. Each read returns up to 64 bytes. Decode the number of bytes in `count` and record the dropped count.

### USB IN receive recovery

If Bulk IN resubmission is rejected while the connection is valid, the driver reports `CDC_ACM_HOST_TRANSFER_SUBMIT_ERROR`. The TX USB worker closes and reopens the connection serially. [CDC host driver](../../components/usb_host_cdc_acm/cdc_acm_host.c)

## RX UART OTA and interruption recovery

Release CDC from other clients and retain the installation journal. Normal installation takes the matching image and manifest.

```sh
python3 creator_tools/device/send_rx_uart_ota.py --port /dev/cu.usbmodemSLASHVIBE_11 --image /path/to/image.bin --manifest /path/to/image.manifest.json --log /path/to/install.jsonl
```

- For interruption before END, add `--recover-interrupted`. Omit `--image` and `--manifest` for recovery only. The script sends at most one ABORT. Within 65 seconds it verifies that the old revision remains RUNNING with detail 0 and offset 0 for at least 12 consecutive seconds. Send a new BEGIN and retransmit from byte 0 after successful recovery.
- For an unconfirmed `end_intent`, reconcile using the original journal and `--verify-revision <target-revision>`. Stop recovery and retain the journal if the device reports VERIFYING, BURNING, REBOOT_PENDING, or BOOT_INFO_ERROR.
- After installation, verify the target revision remains stable. The TX-to-RX bridge budgets are 7 seconds for normal requests, 8 for BEGIN, and 9 for END. Both senders reserve 2 additional seconds. [Firmware timeout definitions](../../components/slashvibe_tx_usb_maintenance/include/slashvibe_mic_ota_timeouts.h)

See [blank-board flashing](../../tools/firmware/flash_blank_board.md) for initial provisioning. For partition migration or Recovery reinstallation on an existing device, see [Factory maintenance and Recovery](factory_flash_recovery.md).
