# Factory maintenance and Recovery

For a blank developer board, confirm you have a Mac app build that can install your SDK image through Recovery, then follow the [blank-board flashing guide](../../tools/firmware/flash_blank_board.md). The maintenance workflow below covers factory-qualified bundles and migration of existing devices. It requires the local maintainer toolset under `creator_tools/`.

The `factory` slot holds minimal CDC OTA Recovery. It drives the BOE/ST7701S display directly to report USB status, update progress, and errors, and continues headless if the display fails. The normal application runs from `ota_0` or `ota_1`.

## Partition layout

| Partition | Address | Size | Purpose |
| --- | --- | --- | --- |
| `factory` | `0x10000` | 0.5 MiB | Recovery with CDC/HDLC maintenance and native status display |
| `ota_0` | `0x090000` | 3 MiB | Application slot A |
| `ui_assets_0` | `0x390000` | 3.5 MiB | UI and font assets for `ota_0` |
| `ota_1` | `0x710000` | 3 MiB | Application slot B |
| `ui_assets_1` | `0xA10000` | 3.5 MiB | UI and font assets for `ota_1` |
| `storage` | `0xD90000` | 2.375 MiB | Two 0.875 MiB sound banks and 640 KiB reserved |
| `ui_meta` | `0xFF0000` | 64 KiB | Resource update transaction metadata |

Recovery includes NVS, TinyUSB CDC, HDLC maintenance, image size and SHA validation, OTA begin/data/end/abort/status, identity/partition/health/restart, attempt records, and native display. Dashboard, LVGL, audio, AW, the HostLink product projection, and joystick input belong to the normal firmware.

## Build

Use ESP-IDF `v5.5.4`.

```sh
sh creator_tools/firmware/build_release_v6.sh
sh creator_tools/firmware/build_recovery_v6.sh
```

The scripts reuse `.build/idf-v5.5.4-recovery-v6` and verify the exact toolchain version, the ESP32-P4 chip revision range `v0.1` through `v1.99`, and a Recovery image smaller than 0.5 MiB. Factory qualification requires a canonical normal build for the same profile, with a partition table identical byte for byte. The blank-board guide uses direct `idf.py` builds for developer provisioning.

## First migration and provisioning

Migrate an old layout in ESP32-P4 ROM download mode. The bundle writes the bootloader, partition table, OTA data, Recovery, and both initial resource slots together. Keep bootloader and partition-table writes in ROM provisioning.

1. Exit the Mac app, serial terminals, and independent senders.
2. Put the device in ROM download mode and identify its port.
3. Create a factory bundle manifest from the normal and Recovery canonical builds of the same source candidate.

```sh
python3 creator_tools/firmware/factory_bundle_manifest.py --create-bundle --profile v6 \
  --source-root . \
  --normal-binding .build/idf-v5.5.4-real-v6/normal-build-binding.json \
  --recovery-binding .build/idf-v5.5.4-recovery-v6/recovery-build-binding.json \
  --manifest .build/factory-bundle-v6.json
```

Each build script generates its build binding from the pre-build source binding. Regenerate builds if the source commit or state changes. The bundle records source commit and state hash, profile, ESP-IDF `v5.5.4`, `partitions.csv`, and the path, address, capacity, size, and SHA-256 for the bootloader, partition table, OTA data, Recovery, and both UI resource images. Both UI images must come from the same compatible candidate.

The flashing tool locks both build directories, validates the bundle, copies the images to a temporary directory, and verifies the copies before writing. Stop on an existing owner, uncertain serial exclusivity, or an image identity mismatch. If an abnormal exit leaves a lock or staging directory, identify its owner first. Confirm the target V6 device, serial port, and partition identity before flashing.

```sh
sh creator_tools/firmware/flash_recovery_factory_v6.sh /dev/cu.usbmodem...
```

Before calling esptool, the script rechecks the manifest profile, layout, addresses, capacities, and SHA-256 values. It requires `lsof` to confirm that no other process owns the target port and generates all flash arguments from the validated manifest. When Recovery starts, use CDC OTA to install the normal application in `ota_0`. Reserve the 0.5 MiB `factory` slot for Recovery.

## Verify

Confirm port ownership. Use the app's maintenance connection, or use the read-only inspection tool after the app exits and the tool has exclusive access.

```sh
python3 creator_tools/device/send_usb_ota.py --port /dev/cu.usbmodem... --inspect recovery
```

`sys.protocol.hello` should report `mode=recovery`. Use `maint.ota.inspect` to confirm `app=slashvibe_recovery`, the running `factory` partition, and health. Check the capability reply on address 5 for Screen OTA support. Stay in maintenance mode during recovery. [Recovery implementation](../../recovery/main/)

Finish recovery by installing the normal application through the Mac app's OTA connection. Record the app build, SDK commit, and V6 board profile, then check the following on the device.

- The installed version matches the target version.
- `running=configured=ota_0` or `running=configured=ota_1`.
- `OTA_HEALTH state=valid pending_verify=0`.
- HostLink, display, joystick, and PTT resume normal operation.

[Normal application updates and verification](ota.md)
