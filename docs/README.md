# SlashVibe Screen development and maintenance

Start with the [SDK setup guide](../README.md) and [board configuration](../components/bsp/Kconfig). The firmware toolchain is ESP-IDF `v5.5.4`.

| Topic | References |
| --- | --- |
| Architecture | [Screen design and implementation boundaries](DESIGN.md) |
| Board profiles | [V7 defaults](../sdkconfig.defaults), [V6 overrides](../sdkconfig.defaults.v6), [pinout and verification](hardware/screen_v7.md) |
| Application development | [Git and worktrees](development/git_workflow.md), [UI changes and hardware comparison](development/ui_style_workflow.md), [C and C++ standards](development/coding_standards.md) |
| Installation and maintenance | [OTA](development/ota.md), [V6 ROM flashing](development/rom_flash_v6.md) |
| Host communication | [Cross-device protocol](development/cross_device_protocol.md), [HDLC implementation](../components/sv_usb_hdlc/), [HostLink implementation](../components/sv_hostlink/), [TX USB receive recovery](development/ota.md#usb-in-receive-recovery) |
| Device behavior | [Settings](../components/sv_settings/), [List ordering and attention focus](DESIGN.md#list-ordering-and-attention-focus), [State transitions](DESIGN.md#state-transition-animation), [Markdown renderer](../components/slashvibe_markdown/README.md) |
| Display | [Display runtime](display/display_runtime.md), [Performance measurement](display/display_runtime.md#display-performance-and-measurement), [Local LVGL changes](display/lvgl_local_changes.md) |
| Testing | [Host and hardware checks](../tests/README.md), [SDK release verification](development/sdk_verification.md) |

For JL/AC710 integration, see the [RX UART/I2S interface](../components/slashvibe_mic_control/README.md), [TX USB maintenance interface](../components/slashvibe_tx_usb_maintenance/README.md), and [pairing state machine](../components/sv_mic/README.md). Cross-device protocol definitions come from the pinned upstream revisions cited by each component.
