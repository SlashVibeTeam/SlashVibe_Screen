# V6 ROM flashing and reinstallation

Use ESP-IDF `v5.5.4` for a blank board, a board with an older partition layout, or a board whose application slots are both unusable. Confirm the V6 board, source revision, partition layout and target serial connector before writing. [Firmware admission and rollback](cross_device_protocol.md#firmware-admission-and-rollback)

1. Build the V6 application with `python tools/firmware/build.py --board v6`. [SDK build instructions](../../README.md#3-build-the-firmware)
2. Quit the Mac app and any terminal holding the target port. Hold BOOT, press RESET, then release BOOT. Find the corresponding ROM download port.
3. With ESP-IDF active, replace the port below with that confirmed port and run this command at the SDK root.

```sh
screen_port=/dev/cu.usbmodem...
idf.py -B .build/idf-v5.5.4-real-v6 \
  -D SV_BOARD=v6 \
  -D SDKCONFIG="$PWD/.build/idf-v5.5.4-real-v6/sdkconfig" \
  -p "$screen_port" flash
```

The standard flash writes the bootloader, partition table, initial OTA data and application to `ota_0`. Fonts, UI assets and sounds ship in the application. Standard flashing preserves NVS. If interrupted, enter ROM download mode again and repeat the standard flash.

| Partition | Offset | Size |
| --- | --- | --- |
| `nvs` | `0x009000` | 16 KiB |
| `ota_0` | `0x010000` | 8128 KiB |
| `ota_1` | `0x800000` | 8128 KiB |

The last 64 KiB of the 16 MiB flash is unallocated. An older layout must migrate through ROM flashing. For an existing release build, run the matching ESP-IDF esptool from that build directory with its generated `@flash_args`. Keep the release manifest and partition summary with the image. [Partition table](../../partitions.csv)

After normal USB enumeration, use the compatible Mac app to confirm the version, ELF identity, `running=configured=ota_0`, `OTA_HEALTH state=valid pending_verify=0` and embedded UI readiness. On previously provisioned devices, verify pairing and settings were retained. Record separate V6 evidence for blank-board provisioning, reinstallation from two failed slots, and subsequent A/B OTA and rollback. [OTA verification](ota.md)
