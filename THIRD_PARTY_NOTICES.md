# Third-party notices

Keep the component and asset notices with the files they cover. The
manifests and lockfiles identify the dependency versions used for SDK builds.

| Material | Notice or provenance |
| --- | --- |
| Espressif PPA, LVGL adapter, ST7701 driver, USB Audio, and CDC-ACM host source | The source provides Espressif copyright and Apache-2.0 SPDX headers. The [Apache-2.0 text](components/esp_lvgl_adapter/LICENSE) and [CDC-ACM host notice](components/usb_host_cdc_acm/LICENSE) are included. |
| Waveshare display code | [Apache-2.0 notice](components/bsp/src/display/LICENSE.waveshare) |
| MD4C Markdown parser | [MIT notice](components/slashvibe_markdown/vendor/LICENSE.md) and [source provenance](components/slashvibe_markdown/vendor/README.md) |
| Source Han Sans and DejaVu Sans in the UI resource pack | [Source Han Sans OFL](assets/fonts/licenses/SourceHanSans-LICENSE.txt), [DejaVu notice](assets/fonts/licenses/DejaVu-LICENSE.txt), and [font source hashes](assets/ui_pack/manifest.txt) |
| Noto Sans CJK glyph references | [SIL Open Font License](assets/fonts/licenses/NotoSansCJK-LICENSE.txt) |
| Geist and Space Grotesk | [Geist OFL](components/slashvibe_markdown/fonts/OFL.txt), [Space Grotesk OFL](assets/fonts/space_grotesk/OFL.txt), and [source font manifest](assets/fonts/space_grotesk/manifest.json) |
| Built-in feedback PCM and its source audio | [UISFX CC0 dedication](components/sv_sound_feedback/assets/LICENSE-AUDIO) and [sound provenance](components/sv_sound_feedback/assets/provenance.json) |
| Downloaded ESP-IDF components, including LVGL and TinyUSB | [Firmware dependency lock](dependencies.lock). See the downloaded components for their notices. |
| LobeHub agent logos | [Source records](simulator/assets/agent_logos/sources.json) and [MIT license](simulator/assets/agent_logos/LICENSE.lobehub.txt). |
| Pigweed HDLC and SDL2 | [Pinned Pigweed configuration](components/sv_usb_hdlc/pigweed.cmake) and [Simulator SDL2 configuration](simulator/CMakeLists.txt). Their upstream source distributions carry the notices. |
