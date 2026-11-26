# Provision a blank SlashVibe Screen

Use this procedure for a blank SlashVibe Screen developer board with ESP32-P4
and 16 MiB of flash. The SDK and ESP-IDF provide the tools for ROM flashing.
The first flash boots Recovery. Before writing the board, confirm you have
access to a SlashVibe Mac app build that can discover a device in Recovery,
install your local SDK application image, and report the installed image
and OTA health. Confirm support for a combined update if you also need to
replace the UI resource pack. You can build and preview the SDK without a
Mac app or a board. [Desktop Simulator](../../README.md#preview-dashboard-on-your-desktop)

For a board with an existing partition layout or data, use the separate
maintainer workflow. [Factory maintenance and Recovery](../../docs/development/factory_flash_recovery.md)

## 1. Build the application and Recovery

[Activate ESP-IDF v5.5.4](../../README.md#2-activate-esp-idf) and run these
commands from the SDK root on macOS or Linux. Build both projects from the
same source checkout with the default board and partition settings.

```sh
app_build="$PWD/.build/idf-v5.5.4-real-v6"
recovery_build="$PWD/.build/idf-v5.5.4-recovery-v6"
screen_builds_ready=

(
  idf_version=$(idf.py --version) || exit 1
  if [ "$idf_version" != 'ESP-IDF v5.5.4' ]; then
    printf 'Expected ESP-IDF v5.5.4. Found %s\n' "$idf_version" >&2
    exit 1
  fi
  idf.py -B "$app_build" -D "SDKCONFIG=$app_build/sdkconfig" \
    -D SDKCONFIG_DEFAULTS=sdkconfig.defaults -D SV_APP=dashboard -D SV_V6_SMOKE=OFF build &&
  idf.py -C recovery -B "$recovery_build" -D "SDKCONFIG=$recovery_build/sdkconfig" \
    -D SDKCONFIG_DEFAULTS=sdkconfig.defaults build
) && screen_builds_ready=1
```

Continue only after both builds succeed. Rerun this step in a new shell or
after changing the source, partition layout, or build settings.
The application build supplies the bootloader, partition table, initial OTA
data, and both UI resource images. Recovery supplies `slashvibe_recovery.bin`.
The application binary `lvgl_demo_v9.bin` is used in step 4.

## 2. Identify the ROM download port

Exit the Mac app and serial tools. Connect just the target board. Hold **BOOT**,
press **RESET** once, then release **BOOT**. List the ports and set `port` to
the ROM download port for that board.

```sh
python -m serial.tools.list_ports -v
port=/dev/cu.usbmodem...
python -m esptool --chip esp32p4 --port "$port" --before no_reset \
  --after no_reset_stub flash_id
```

Check the reported MAC against the target device and confirm the detected flash
size is 16 MiB. Keep the same device and port connected for the write.
[Espressif flash identification](https://docs.espressif.com/projects/esptool/en/release-v4/esp32/esptool/basic-commands.html#read-spi-flash-id-flash-id)

## 3. Write the factory image set

Run this block in the same shell. It checks the build outputs and reads the
target partition-table sector before writing. A non-erased sector stops the
procedure. The write uses the bootloader and resource images from the
application build and puts Recovery in the 512 KiB `factory` partition.
The application's generic `idf.py flash` targets that same address with
`lvgl_demo_v9.bin`, so use the explicit image set below.

```sh
(
  set -eu
  : "${screen_builds_ready:?Run both builds successfully in step 1 in this shell}"
  : "${app_build:?Set app_build in step 1}"
  : "${recovery_build:?Set recovery_build in step 1}"
  : "${port:?Set port to the confirmed ROM download port}"

  python - "$app_build" "$recovery_build" <<'PY'
import json
from pathlib import Path
import sys

app, recovery = map(Path, sys.argv[1:3])
for build, profile in (
    (app, "CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL=y"),
    (recovery, "CONFIG_SLASHVIBE_RECOVERY_BOARD_REAL_V6=y"),
):
    if profile not in (build / "sdkconfig").read_text().splitlines():
        raise SystemExit(f"Unexpected board profile in {build}")

table = "partition_table/partition-table.bin"
if (app / table).read_bytes() != (recovery / table).read_bytes():
    raise SystemExit("Application and Recovery partition tables differ.")

boot_images = {
    "0x2000": "bootloader/bootloader.bin",
    "0x8000": table,
    "0xd000": "ota_data_initial.bin",
}
ui0 = "mmap_build/ui_pack/ui_assets_0/ui_assets_0.bin"
ui1 = "mmap_build/ui_pack/ui_assets_1/ui_assets_1.bin"
settings = {"flash_mode": "dio", "flash_freq": "80m", "flash_size": "16MB"}

for build, expected in (
    (app, {**boot_images, "0x10000": "lvgl_demo_v9.bin", "0x390000": ui0, "0xa10000": ui1}),
    (recovery, {**boot_images, "0x10000": "slashvibe_recovery.bin"}),
):
    args = json.loads((build / "flasher_args.json").read_text())
    if args["extra_esptool_args"]["chip"] != "esp32p4" or args["flash_settings"] != settings:
        raise SystemExit(f"Unexpected target or flash settings in {build}")
    if args["flash_files"] != expected:
        raise SystemExit(f"Unexpected image paths or offsets in {build}")

for image, limit in (
    (app / boot_images["0x2000"], 0x6000),
    (app / table, 0x1000),
    (app / boot_images["0xd000"], 0x2000),
    (recovery / "slashvibe_recovery.bin", 0x080000),
    (app / ui0, 0x380000),
    (app / ui1, 0x380000),
):
    if not 0 < image.stat().st_size <= limit:
        raise SystemExit(f"Image does not fit its flash region: {image}")

ota_data = (app / boot_images["0xd000"]).read_bytes()
if ota_data != b"\xff" * 0x2000:
    raise SystemExit("Expected erased initial OTA data so the bootloader selects Recovery.")
PY

  table_dump=$(mktemp)
  trap 'rm -- "$table_dump"' EXIT
  python -m esptool --chip esp32p4 --port "$port" --before no_reset \
    --after no_reset_stub read_flash 0x8000 0x1000 "$table_dump"
  python - "$table_dump" <<'PY'
from pathlib import Path
import sys

if Path(sys.argv[1]).read_bytes() != b"\xff" * 0x1000:
    raise SystemExit("Target partition-table sector is not erased. Factory write cancelled.")
PY

  python -m esptool --chip esp32p4 --port "$port" --baud 460800 --before no_reset \
    --after hard_reset write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB \
    0x2000 "$app_build/bootloader/bootloader.bin" \
    0x8000 "$app_build/partition_table/partition-table.bin" \
    0xd000 "$app_build/ota_data_initial.bin" \
    0x10000 "$recovery_build/slashvibe_recovery.bin" \
    0x390000 "$app_build/mmap_build/ui_pack/ui_assets_0/ui_assets_0.bin" \
    0xa10000 "$app_build/mmap_build/ui_pack/ui_assets_1/ui_assets_1.bin"
)
```

If the board stays in download mode after the write, release **BOOT** and
press **RESET**. Check that the device comes back as `SlashVibe-Recovery`.

## 4. Install the normal application

Open the compatible Mac app, confirm it identifies the device in Recovery,
and use its Screen OTA flow to install `$app_build/lvgl_demo_v9.bin`. The first
update targets `ota_0`. For a combined update, use the matching
`$app_build/mmap_build/ui_pack/ui_assets_0/ui_assets_0.bin` from the same
build. The Mac app owns CDC during installation.

After restart, verify the expected application identity and version, confirm
`running=configured=ota_0`, and check `OTA_HEALTH state=valid pending_verify=0`.
Record the Mac app build and SDK commit for hardware acceptance. If the
outcome is uncertain, retain the activation journal and reconcile device
state before starting another installation.
[OTA verification](../../docs/development/ota.md#lifecycle) · [Partition layout](../../partitions.csv)
