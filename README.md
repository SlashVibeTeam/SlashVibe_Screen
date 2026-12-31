<div align="center">

# SlashVibe Screen Firmware

🌐 [slashvibe.ai](https://slashvibe.ai) · 💬 [Discord](https://discord.com/invite/VXBQ4wPphY) · 🛒 [Get a device](https://www.kickstarter.com/projects/loda/slashvibe)

<img src="docs/assets/sdk-wall.gif" alt="Apps, widgets and agent integrations built with the SlashVibe SDK, around a SlashVibe screen" width="480">

</div>

Develop and build firmware for SlashVibe Screen. The SDK includes the ESP32-P4 board support package, an LVGL UI runtime, USB host integration, microphone and input services, firmware update support, and a desktop simulator. Applications plug into the shared runtime through a small C interface.

SlashVibe Screen has 16 MiB of flash, PSRAM, and one 3.97-inch BOE display with an 800 x 480 logical canvas, of which the cover leaves the left 755 columns visible. Board configuration and pin assignments are defined in [the BSP settings](components/bsp/Kconfig) and [firmware defaults](sdkconfig.defaults).

Build, extend, and preview the SDK on your development computer. Install a custom image through the ESP-IDF ROM flashing workflow or use a compatible SlashVibe Mac app for local-image OTA on a provisioned device with a matching layout. [Device installation](#install-firmware-on-slashvibe-screen)

## Development setup for coding agents

Install **ESP-IDF v5.5.4** for ESP32-P4, activate it, and build the default Dashboard from the SDK root. If v5.5.4 is already installed, start with activation using the existing installation path.

### 1. Download and install ESP-IDF

Use the official Espressif repository and clone the `v5.5.4` tag recursively to include its submodules. Install ESP-IDF outside the SDK checkout and use paths without spaces. [Official ESP-IDF v5.5.4 release](https://github.com/espressif/esp-idf/releases/tag/v5.5.4)

If your machine needs host tools such as Git or Python, use Espressif's setup guide for your operating system. [macOS and Linux prerequisites](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/get-started/linux-macos-setup.html) / [Windows prerequisites](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/get-started/windows-setup.html)

**macOS and Linux**

```sh
mkdir -p "$HOME/esp"
git clone --branch v5.5.4 --recursive https://github.com/espressif/esp-idf.git "$HOME/esp/esp-idf-v5.5.4"
"$HOME/esp/esp-idf-v5.5.4/install.sh" esp32p4
```

**Windows PowerShell**

With Git and Python available on `PATH`, install from the tagged checkout.

```powershell
$idfSourceDir = Join-Path $env:USERPROFILE 'esp\esp-idf-v5.5.4'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $idfSourceDir) | Out-Null
git clone --branch v5.5.4 --recursive https://github.com/espressif/esp-idf.git $idfSourceDir
& (Join-Path $idfSourceDir 'install.ps1') esp32p4
```

### 2. Activate ESP-IDF

Run the activation commands in each new shell that will run `idf.py`. The version check should print `ESP-IDF v5.5.4`.

**macOS and Linux**

```sh
. "$HOME/esp/esp-idf-v5.5.4/export.sh"
idf.py --version
```

**Windows PowerShell**

```powershell
$idfSourceDir = Join-Path $env:USERPROFILE 'esp\esp-idf-v5.5.4'
. (Join-Path $idfSourceDir 'export.ps1')
idf.py --version
```

If you used Espressif's Windows installer, you can also open its ESP-IDF v5.5.4 PowerShell shortcut.

### 3. Build the firmware

From a Git checkout, run these commands at the SDK root in the activated ESP-IDF shell. Use the ESP-IDF PowerShell environment on Windows.

```text
python tools/firmware/build.py --init-git-excludes
python tools/firmware/build.py
```

Run the first command once per checkout. It stores rules for generated files in the local Git excludes. The default build targets **Dashboard on V7** and uses the board settings in [sdkconfig.defaults](sdkconfig.defaults) and the standard [partition layout](partitions.csv). Run `python tools/firmware/build.py --help` for all options.

The build produces `lvgl_demo_v9.bin` and its `lvgl_demo_v9.elf` symbol file. Fonts, UI resources, and built-in sounds are embedded in the application image. The command reports the output directory, and [version.txt](version.txt) supplies the application version.

- V7 uses `.build/idf-v5.5.4-real-v7`. For V6, run `python tools/firmware/build.py --board v6` to build in `.build/idf-v5.5.4-real-v6`. Each board has its own configuration, ESP32-P4 revision range and pin assignments. [Board profiles and checks](docs/hardware/screen_v7.md)
- Use `--app recorder` or `--app task_reader` to build an example. Switching applications reuses the build directory, so copy any images you need before rebuilding.
- Use `--configure-only` to check configuration without compiling.
- Add `--dirty-owner "local app edits"` when building with intentional local source changes. For an unpacked source archive, use the direct ESP-IDF commands for [V7](docs/hardware/screen_v7.md#build-and-verify) or [V6](tools/firmware/flash_blank_board.md).

### 4. Start developing

Use the examples below to choose an application and find its source. Follow the application interface to add a page or a new app, then rebuild with the matching `SV_APP` value and run the relevant checks. [Starting applications](#choose-a-starting-application) / [Application extension guide](#add-your-own-application) / [Verification](#verify-changes)

## Choose a starting application

The CMake option `SV_APP` selects one application per firmware image.

| Application | What it provides | Entry point |
| --- | --- | --- |
| `dashboard` | Default product UI with host-supplied tasks, task details, metrics, and recording status. Enables USB JPEG display streaming. | [Dashboard app](apps/dashboard/app.c) |
| `recorder` | Minimal LVGL application that shows the live microphone level and TX battery status. | [Meter example](apps/recorder/) |
| `task_reader` | Minimal application that registers a HostLink task receiver and displays a read-only view of the latest task snapshot. | [Task reader example](apps/task_reader/) |

## Add your own application

Create `apps/hello_screen/CMakeLists.txt` with the source list.

```cmake
set(app_sources "${CMAKE_CURRENT_LIST_DIR}/app.c")
```

Create `apps/hello_screen/app.c` and export the application descriptor declared in [sv_app.h](apps/include/sv_app.h).

```c
#include "sv_app.h"

static bool create_page(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);
    if (label == NULL) {
        return false;
    }

    lv_label_set_text(label, "Hello, Screen");
    lv_obj_set_style_text_color(label, lv_color_hex(0xffffff), 0);
    lv_obj_center(label);
    return true;
}

const sv_app_t sv_selected_app = {
    .create_page = create_page,
};
```

Build the new application from your checkout.

```text
python tools/firmware/build.py --app hello_screen --dirty-owner "local app edits"
```

The common runtime initializes the board and provides the page's LVGL parent and the shared boot and update screens. `create_page` is required. Use the optional hooks in `sv_app_t` for startup, input, and page updates. With direct ESP-IDF commands, select this application using `-D SV_APP=hello_screen`.

- Use `app_requires` for ESP-IDF component dependencies and `app_include_dirs` for app-local headers. An optional `Kconfig` adds settings for the selected application. Put reusable ESP-IDF components under the application's `components/` directory. [Application build integration](main/CMakeLists.txt)
- For host task data, follow the task reader's registration of `sv_hostlink_task_receiver` and use the bounded task-window API. For microphone level and TX battery, follow the recorder example. [Task reader descriptor](apps/task_reader/app.c) / [Recorder meter](apps/recorder/pages/meter.c)
- Keep LVGL object changes on the existing UI task. Publish state from USB, audio, OTA, and background workers through bounded queues or snapshots. Copy any input sample you need after its callback returns. [Application interface](apps/include/sv_app.h)
- Use the existing CDC transport for host integration. It has one reader and a serialized writer. Route standalone diagnostics through an exclusive connection after the Mac app and any serial terminal have closed their handles. [CDC transport implementation](components/sv_hostlink/src/transport/)

## Dependencies

- The first firmware configuration needs access to the Espressif Component Registry and GitHub, or equivalent local caches. ESP-IDF populates `managed_components/` with the locked versions of LVGL 9.4.0, ESP TinyUSB 2.2.0, TinyUSB 0.21.0~1, and the other display, font, and input dependencies. CMake retrieves a pinned revision of Pigweed for HDLC. [Component lockfile](dependencies.lock) / [Pigweed configuration](components/sv_usb_hdlc/pigweed.cmake)
- The default build uses checked-in UI and audio assets. Font regeneration uses Node.js and `npx` with `lv_font_conv@1.5.3`. Sound regeneration uses Python 3 and macOS `afconvert`. [UI resource inputs](assets/ui_pack/) / [Asset generators](tools/assets/) / [Third-party notices](THIRD_PARTY_NOTICES.md)

## Preview Dashboard on your desktop

On macOS or Linux, install a host toolchain with C11 and C++ support, CMake 3.22 or later, and Ninja. From the SDK root, build and open Dashboard.

```sh
sh tools/simulator/run_lvgl_simulator.sh
```

The simulator shares Dashboard state and its LVGL renderer with the firmware and builds without ESP-IDF. The first launch from a fresh checkout downloads the pinned LVGL 9.4.0 sources and SDL2 if it is missing. Later launches reuse dependencies in `.build/lvgl-simulator`. For an offline first build, use an installed SDL2 and pass `--lvgl-root /absolute/path/to/lvgl-9.4.0` to use a matching local source tree.

Use the arrow keys to move focus and open or close task details. Pass `--capture-once-dir` with an output directory to save a representative frame. For Dashboard colors, sizing, or animation, start with the renderer's [style catalog](apps/dashboard/components/slashvibe_dashboard_lvgl/internal/slashvibe_dashboard_lvgl_style_catalog.h) and recheck the relevant fixture. [Simulator controls and scenarios](simulator/README.md) / [UI development workflow](docs/development/ui_style_workflow.md)

## Install firmware on SlashVibe Screen

Confirm the board, partition layout, and Mac app compatibility before writing firmware. V6 and V7 share two 8128 KiB application slots and store UI and audio assets in the application image. The partition layout alone cannot identify the board. Use an image built for the exact hardware profile. [Partition layout](partitions.csv)

- **V7.** Verify the V7 profile and chip revision before installation. The V7 hardware checks are pending. [V7 board guide](docs/hardware/screen_v7.md)
- **Provisioned V6 with a matching layout.** Use Mac app-owned OTA. After reboot, confirm the expected application, version and ELF identity, running and configured slots, and `OTA_HEALTH state=valid pending_verify=0`. Keep the activation journal if the result is uncertain. [OTA workflow](docs/development/ota.md)
- **Blank V6, older partition layout, or two unusable application slots.** Use the standard ESP-IDF ROM flashing workflow. [V6 ROM flashing](docs/development/rom_flash_v6.md)

## Controller and receiver firmware

SlashVibe has two more pieces of firmware besides the screen firmware in this repository:

- **Wireless controller (TX):** the handheld part with the microphone, joystick, buttons, and battery. It sends audio and input over a 2.4 GHz link. When docked, it connects to the screen over USB for pairing, updates, and maintenance.
- **Receiver (RX):** a radio module inside SlashVibe Screen. It receives audio and input from the controller and passes them to the screen over UART (control and status) and I2S (audio).

Both run on a dedicated wireless audio chip and are built with that chip's proprietary SDK. Their source code cannot be published because the chip's SDK is licensed under terms that do not allow redistribution. They ship as prebuilt firmware packages, which official firmware updates install through the screen. You do not need to build them to develop screen firmware.

The complete communication protocol is public. The screen-side code in this repository implements everything the screen exchanges with the receiver and the controller: message framing, control and status messages, input and battery reports, audio format, pairing, and firmware updates. See [RX control and audio](components/slashvibe_mic_control/README.md), [TX USB maintenance](components/slashvibe_tx_usb_maintenance/README.md), [pairing](components/sv_mic/README.md), and [shared wire codec](components/slashvibe_wire/). The [cross-device protocol reference](docs/development/cross_device_protocol.md) documents the Screen-facing links. The protocol between the Mac app and the device is documented in [SlashVibe_APP](https://github.com/SlashVibeTeam/SlashVibe_APP).

## Verify changes

Run the SDK host checks on macOS or Linux with C11/C++20, AddressSanitizer, UndefinedBehaviorSanitizer, CMake and Python 3. They cover Dashboard commands, recording cues, settings, CDC reconnection, Waiting, USB audio, pairing, TX control and controller OTA progress.

```sh
sh tools/verify_sdk.sh
```

Verify display output, physical inputs, audio, and TX connections on the matching hardware. For V6 smoke checks, build with `python tools/firmware/build.py --board v6 --smoke` and run the tests through the existing CDC connection owner. Record the repository, commit, clean or dirty source state, hardware profile, and installed partition with test results. [Test entry points](tests/README.md) / [SDK release verification](docs/development/sdk_verification.md)

## Source index

### Firmware and applications

| Path | Where to look |
| --- | --- |
| [CMakeLists.txt](CMakeLists.txt), [main/CMakeLists.txt](main/CMakeLists.txt) | Firmware project definition, application selection, component dependencies, and source registration. |
| [sdkconfig.defaults](sdkconfig.defaults), [sdkconfig.defaults.v6](sdkconfig.defaults.v6), [dependencies.lock](dependencies.lock), [partitions.csv](partitions.csv), [version.txt](version.txt) | V7 defaults, V6 overrides, locked dependencies, flash layout, and firmware version. |
| [main/main.c](main/main.c), [main/slashvibe_app_runtime.c](main/slashvibe_app_runtime.c) | Boot sequence, service startup, and selected application wiring. |
| [main/ui/](main/ui/), [main/hostlink/](main/hostlink/), [main/maintenance/](main/maintenance/) | Board-to-UI bindings, CDC transport integration, and device maintenance commands. See also [audio](main/audio/), [settings](main/settings/), and [OTA](main/ota/) bindings. |
| [apps/include/sv_app.h](apps/include/sv_app.h) | Application descriptor and lifecycle hooks. |
| [Dashboard core](apps/dashboard/components/slashvibe_dashboard_core/), [Dashboard renderer](apps/dashboard/components/slashvibe_dashboard_lvgl/) | Dashboard state, action handling, and presentation logic in the core. Pages, widgets, styling, and motion in the shared LVGL renderer. |
| [apps/dashboard/](apps/dashboard/) | Device-side Dashboard adapters, task integration, input handling, and app-specific assets. |

### Shared components

| Path | Where to look |
| --- | --- |
| [bsp](components/bsp/), [esp_lvgl_adapter](components/esp_lvgl_adapter/), [ST7701 driver](components/espressif__esp_lcd_st7701/), [PPA driver](components/esp_driver_ppa/) | Board configuration, display and USB bring-up, and rendering drivers. Start with [BSP Kconfig](components/bsp/Kconfig) for hardware settings. |
| [sv_ui_runtime](components/sv_ui_runtime/), [slashvibe_markdown](components/slashvibe_markdown/) | Common display lifecycle, UI fonts and resource health, system views, and Markdown rendering. |
| [sv_hostlink](components/sv_hostlink/), [sv_usb_hdlc](components/sv_usb_hdlc/), [sv_hostlink_tasks](components/sv_hostlink_tasks/) | CDC dispatch and device services, HDLC framing, and transactional task snapshots. |
| [sv_streaming](components/sv_streaming/), [usb_device_uac](components/usb_device_uac/), [usb_host_cdc_acm](components/usb_host_cdc_acm/) | USB Vendor JPEG display streaming, USB audio device, and CDC host driver for TX maintenance. |
| [sv_input](components/sv_input/), [sv_mic](components/sv_mic/), [sv_sound_feedback](components/sv_sound_feedback/) | Joystick and button routing, microphone PCM and pairing, and queued audio cues. |
| [slashvibe_mic_control](components/slashvibe_mic_control/), [slashvibe_tx_usb_maintenance](components/slashvibe_tx_usb_maintenance/), [slashvibe_wire](components/slashvibe_wire/) | RX UART control, TX USB maintenance, and shared wire codec primitives. |
| [sv_settings](components/sv_settings/), [sv_ota](components/sv_ota/), [debug](components/debug/) | NVS-backed settings, application OTA and boot health, and device diagnostics. |

### Tools and references

| Path | Where to look |
| --- | --- |
| [assets/](assets/), [tools/assets/](tools/assets/) | Shared graphics and fonts, checked-in resource inputs, and asset generators. |
| [simulator/](simulator/), [tools/simulator/](tools/simulator/) | Desktop Dashboard fixtures, captures, and simulator launch scripts. |
| [tools/firmware/](tools/firmware/) | Cross-platform build helper and [blank-board flashing guide](tools/firmware/flash_blank_board.md). |
| [SlashVibe Audio](tools/slashvibe_audio/index.html) | Play local files and test signals through a selected audio output. Open the HTML file in Edge or Chrome, or run [Start.cmd](tools/slashvibe_audio/Start.cmd) on Windows. |
| [tests/](tests/) | Host regression tests and opt-in hardware smoke tests. |
| [docs/DESIGN.md](docs/DESIGN.md), [docs/README.md](docs/README.md) | Screen architecture, board references, display behavior, and integration and maintenance guides. |
| [skills/](skills/) | Optional ESP-IDF build and serial debugging workflow. |

For cross-device development, check the framing used by this build and the capabilities negotiated with the device. [Screen HDLC implementation](components/sv_usb_hdlc/)

## Contributing

We welcome issues and pull requests. Please read [CONTRIBUTING.md](CONTRIBUTING.md) first: run the checks, sign off your commits, and open a pull request targeting `main` using the repository template.

Questions and ideas are welcome on our [Discord](https://discord.com/invite/VXBQ4wPphY).

Found a security issue? Please don't open a public issue — follow [SECURITY.md](SECURITY.md).

## License

The SlashVibe Screen SDK is governed by the standard GNU Affero General Public License v3.0 (AGPL-3.0), available in [LICENSE](LICENSE).

Use of the SlashVibe Screen SDK for commercial purposes is permitted, subject to full compliance with the terms and conditions of the AGPL-3.0 license.

Should you require a commercial license that provides an exemption from the AGPL-3.0 requirements, please contact us at hello@slashvibe.ai.

Third-party components and assets carry their own notices. [Third-party notices](THIRD_PARTY_NOTICES.md)

### Trademarks

SlashVibe and the SlashVibe logo are trademarks and are not licensed under the AGPL-3.0. You may say that your project works with or is based on SlashVibe. Please don't use the name or logo as the name of your own product, or in a way that suggests your build is official or endorsed by us.
