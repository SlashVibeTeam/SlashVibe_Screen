# Screen, TX, and RX OTA

## Screen single-image OTA

The Mac app initiates product updates. `CDCBoardTransport` owns the physical CDC connection shared by HostLink, settings synchronization, input, and Screen OTA. Screen uses HDLC address 2 for firmware identity and health and address 5 for write transactions. Confirm that your Mac app accepts local SDK images and verifies image identity, slots and health after reconnecting. Screen releases streaming display ownership before OTA.

The 16 MiB V6 layout includes two 8128 KiB application slots. Fonts, UI and built-in sounds travel with the application during updates and rollback. A pending image must load its embedded UI fonts before confirmation. The diagnostic `SVDBG:UI_ASSETS` identifies the resources as `partition=app_embedded`.

Before writing, read fresh layout evidence using address 5 `0x01 arg0=1` and its `0x85` reply. Match profile, slot capacity and `layout_sha256` against the image manifest, and verify the image SHA-256. A board with a mismatched layout must migrate through standard ROM flashing. Query the device's maximum chunk size and cap DATA at the minimum of the sender limit, the advertised limit, and 512 bytes. [Wire contract](cross_device_protocol.md#firmware-admission-and-rollback) · [V6 ROM flashing](rom_flash_v6.md)

## Lifecycle

1. The app obtains exclusive OTA ownership and reads device identity, partition, and health.
2. The app validates the image descriptor, image hash and current layout evidence. Production image versions use numeric `major.minor.patch`.
3. Screen receives BEGIN, erases the inactive partition, and opens it for writing.
4. Write DATA in offset order. Each frame ends with an ACK or an explicit error.
5. The app persists the activation journal before END. P4 checks image size and SHA-256, calls `esp_ota_end()`, records the attempt, and sets the boot partition. The sender matches ACK and DONE to this END.
6. On reboot, Screen disables the backlight and waits for the panel to go dark before calling `esp_restart()`. This hides the cyan DSI fallback during the restart interval.
7. After USB re-enumeration, the app performs hello again and reconciles using `diag.firmware.read` and `maint.ota.inspect`.

After `0x83 DONE` on address 5, END ACK, or USB re-enumeration, confirm all of the following before reporting success.

- The application name, version, and ELF SHA-256 match the target image.
- The running and configured partitions both match the target slot.
- `health=valid` and `pending_verify=false`, corresponding to `OTA_HEALTH state=valid pending_verify=0`.

## Update UI and boot health

P4, TX, and RX share the update screen. The `0x85` capability response on HDLC address 5 advertises the UI with flag `0x10`. Command `0x70` changes only the display.

The Mac verifies that P4-to-TX USB/POGO is `READY` before processing targets in bundle order. It supplies waiting states, target indices, and results. Actual byte counts come from the local P4 OTA and TX/RX bridge replies. The communication worker publishes bounded snapshots to `display_lifecycle`, and the LVGL timer updates the page. The Mac controls the final result of a bundle update.

For an individual TX or RX update, Screen dismisses the verification page after the expected running revision matches for at least 12 seconds. A missing or different revision or a gap longer than 3 seconds restarts the observation. If the END reply was lost, the bridge uses QUERY to reconcile the sent END. After 125 seconds without progress, the display shows `Update needs attention. Check Mac.` for 5 seconds. Dismissing the page leaves the activation journal and maintenance state under the host's control. [Display lifecycle](../../components/sv_ui_runtime/src/display/display_lifecycle.c)

On a `pending_verify` boot, the first visible frame displays `Checking update` and `Do not power off or disconnect USB`. The progress bar and percentage are hidden. The UI initializes behind the overlay, and input and the startup cue wait for local confirmation. After the boot gates and embedded fonts are ready, the next 250 ms health sample invokes SDK confirmation. The 20-second boot deadline and rollback remain active. The LVGL timer removes the overlay after UI initialization and `state=valid pending_verify=0`. A Mac completion or clear message cannot remove it early. TX/RX updates can continue after confirmation.

## Unknown outcome

Power loss, USB disconnection, or app exit can leave the transaction at `outcomeUnknown`. Retain the activation journal, hold new OTA operations, and reconcile after reconnecting before making any decision about END.

- Firmware identity
- Running and configured partitions
- OTA health
- Write state, offset, and target partition in `0x82 STATUS` on address 5

Continue updates after reconciliation establishes a definite terminal state.

## Build and verification

Use ESP-IDF `v5.5.4` and `creator_tools/firmware/build_release_v6.sh` for the V6 release build. Verify on the target hardware with the exact Mac app build intended for release. Record the app build, SDK source identity, hardware profile, image SHA-256, old and new versions, partitions, reconnect, and final health. Include ROM provisioning, normal OTA and A/B rollback in the release evidence. Mark the hardware checks `BLOCKED_V6` if the board or connection is unavailable. [SDK firmware build](../../README.md#3-build-the-firmware) · [Hardware verification](../../tests/README.md)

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

See [V6 ROM flashing](rom_flash_v6.md) for blank-board installation, partition migration and reinstallation after both slots fail.
