# Install SlashVibe Screen on a blank V6 board

Use the ESP-IDF `v5.5.4` ROM flashing workflow to install the normal application in `ota_0`. The same workflow migrates older partition tables or reinstalls a device with two unusable application slots. [V6 ROM flashing and reinstallation](../../docs/development/rom_flash_v6.md)

For an unpacked source archive, activate ESP-IDF and build the default Dashboard application from the archive root before following the ROM flashing guide.

```sh
build_dir=.build/idf-v5.5.4-real-v6
idf.py -B "$build_dir" -D SV_BOARD=v6 -D SDKCONFIG="$PWD/$build_dir/sdkconfig" build
```
