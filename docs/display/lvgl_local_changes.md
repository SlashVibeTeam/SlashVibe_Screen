# LVGL Local modification

## The current constraints

- For the V6 official profile, use ESP-IDF `v5.5.4` and a 52-row LVGL draw buffer.
- The LVGL and display adapter still maintain a single writer; business components should not directly manipulate the framebuffer owner.
- The PPA is only used for narrow paths that have already limited input formats, cropping ranges and fallback. You cannot enable unproven security
  General `CONFIG_LV_USE_PPA` drawing unit.
- Only screenshots and OTA presentation barriers need to follow the same display lifecycle as normal rendering. No second display owner is established.

## The patches currently retained are as follows:

### The memory strategy for character buffer and ellipsis text

`components/sv_ui_runtime/src/render/slashvibe_draw_memory.c` is a dedicated allocator for font work buffer installation: the application size includes an alignment margin.
When ≤4096 B, prioritize high-speed internal RAM (`INTERNAL|DMA|8BIT`); otherwise, revert to PSRAM. Larger values are also supported.
The buffer is placed directly in PSRAM. The alignment of LVGL, stride, and label-based release behaviors are retained. DMA capability is also preserved.
Exclude the LP/RTC RAM, as it does not represent text rendering using DMA.

`components/sv_ui_runtime/src/render/slashvibe_lvgl_label_snapshot.c` Obtain a copy of the text before the DOTS label drawing task is assigned.
Avoid affecting the two software workers in progress during dimension measurement recovery/reset with the terminator. The copy uses the same 4096 B.
Boundary policy, held and released by the drawing task. It is not duplicated, nor is there a text hint pointing to the original label.
Normal labels continue to follow the original LVGL path. The restoration first ensures that parallel drawings are correct and not equivalent to cross-bracket caches.

Simulator CTest `lvgl_label_snapshot` Verifies the drawing tasks after source text truncation or tag destruction, as well as the normal WRAP and existing `text_local` paths. When double worker pressure is required, configure `SLASHVIBE_BUILD_PARALLEL_RENDER_TESTS=ON` and run `parallel_label_stress`. Use `SLASHVIBE_PARALLEL_RENDER_ASAN=ON` to check for address errors. For CMake and CTest settings, see [Rendering Configuration](../../simulator/CMakeLists.txt).

Only the list and details are transferred. The list that is cropped along the edge of the details page is obscured. The sampling boundary of the A8 marker is retained, and the list width is restored when the transition ends or is canceled. CTest `dashboard_detail_occlusion` is used to compare the transition between normal and weakened animations with RGB565 pixels.

### OTA Status page rendering barrier

`esp_lvgl_adapter` Maintains the presentation epoch between the framebuffer submission and the hardware completion callback. OTA In
Before entering Flash for writing or verification, the LVGL owner executes the `capture -> refresh -> wait` within the same critical zone.
Confirm that `Receiving` or `Verifying` is truly presented through the continuous refresh link. No timeout, no new submissions, or
All unsupported profiles will fail to close, and no fixed delay will be used to pretend to be the first-frame evidence.

The files involved:

- `components/esp_lvgl_adapter/include/esp_lv_adapter_display.h`
- `components/esp_lvgl_adapter/src/adapter/esp_lv_adapter.c`
- `components/esp_lvgl_adapter/src/display/`
- `components/esp_lvgl_adapter/src/display/bridge/v9/lvgl_bridge_v9.c`

### RGB565 Narrow-path acceleration

For local LVGL blend hooks, only known-safe RGB565 translucent solid fill is attempted; no continuous lines, DMA capabilities,
Return to the LVGL software path immediately when there are conditions for cropping, formatting, or size. The ARGB8888 additive to the RGB565 is done quickly locally.
Only the pixels with alpha value equal to 0 will be skipped in the path. For other blend modes, the general implementation will still be used.

The files involved:

- `managed_components/lvgl__lvgl/src/draw/sw/blend/lv_draw_sw_blend.c`
- `managed_components/lvgl__lvgl/src/draw/sw/blend/lv_draw_sw_blend_to_rgb565.c`
- `components/sv_ui_runtime/src/render/display_blend_accel.c`

The PPA blend hook is disabled by default; it is a diagnostic feature, not a product performance baseline. The internal 80-row work slice is just...
The PPA temporary working block size is unrelated to the 52-line LCD draw buffer.

### Dummy-draw diagnostic entry

The adapter exposes a controlled dummy-draw framebuffer for use in screenshot capture and for directional fade/Aurora performance diagnostics.
The ownership of the framebuffer is not transferred to the caller. The product page must function correctly without relying on diagnostic commands or benchmarks.

The files involved:

- `components/esp_lvgl_adapter/include/esp_lv_adapter.h`
- `components/esp_lvgl_adapter/src/`
- `components/debug/src/display/fade_bench.c`

## Retracted direction

- 80 lines of formal LCD draw buffer: The remaining memory during runtime and the pressure from screenshot tasks are unacceptable. It has been reduced to 52 lines.
- General LVGL PPA drawing unit: The trimming and tile processing still do not meet the current product requirements.
- LVGL snapshot fade: Triggers a panic under the combination of dual software draw unit/display, keeping it closed.
- The dummy-draw Aurora/PPA fade is enabled by default: only the diagnostic entry is preserved, and it is not used as the current product path.
