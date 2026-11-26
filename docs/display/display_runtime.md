# Screen display runtime boundaries

## Ownership

The display runtime owns the startup overlay, the transition to Dashboard,
the OTA progress overlay, display continuity during flash writes, fullscreen
fades, blend and PPA diagnostics, Aurora animation admission, LVGL flush, and
driver scheduling. Dashboard UI owns the workspace, list, detail view, token
metrics, focus, and scrolling. Keep backlight, DSI, and animation admission
under the display runtime.

`display_runtime_animation` gates overlay animations. A fullscreen fade
test, a paused display lifecycle such as OTA or waiting for reboot, and an
active OTA session all block Aurora. Performance experiments live in
`display_blend_accel`, `fade_bench`, `display_lifecycle`, and `aurora`.

### Glyph buffer memory

`slashvibe_draw_memory` installs the font draw-buffer allocation policy
under the UI lock before creating application objects. Allocations up to
4096 bytes, including alignment overhead, prefer `INTERNAL|DMA|8BIT` and fall
back to PSRAM. Larger allocations use PSRAM directly. The DMA capability
selects high-performance RAM. It does not indicate that glyphs use DMA.
Ordinary malloc can fall into LP/RTC RAM because that region also advertises
`INTERNAL`, which alone cannot identify high-performance DRAM.

The policy replaces only font-buffer allocation and release. LVGL alignment,
stride, cache hooks, per-label release, the system heap, images, layers,
glyph pixels, and application animations retain their existing behavior.
Each of the two software workers holds the current label buffer. V6 disables
`ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP`.

## Display performance and measurement

V6 uses an 800 x 480 RGB565 display, 52-line draw buffers, and two software
draw workers. List reordering, status text scrolling, and focus outline
redraws add work. The Mac can coalesce intermediate high-frequency projections
and still send the final state. Per-character animation allocates objects
for the actual text length, avoiding two maximum-length label sets per row.
[BSP configuration](../../components/bsp/Kconfig) · [Local LVGL changes](lvgl_local_changes.md)

At rest, `UI DEBUG fps=0` indicates that no refresh was requested. When
debugging a missing update, check `lvgl_running`, active animation
controllers, input replies, and the last full sampling interval. For
hardware measurements, record the board profile, image identity, and scene.
Compare frame time, low frame rate, dirty regions, and input replies. Check
that controllers settle within about a second after interaction. For
long-running checks, track LVGL objects, PSRAM use, and controller counts.

## Two causes of the cyan display during OTA

### Keep DSI DMA running during flash writes

In ESP-IDF `v5.5.4`,
`components/esp_lcd/dsi/esp_lcd_panel_dpi.c` uses
`mipi_dsi_dma_trans_done_cb()` to re-enable DMA after each frame. The project
keeps `SPI_FLASH_AUTO_SUSPEND` disabled. If the DW-GDMA interrupt is not
cache-safe, flash erase or writes can defer it while cache is disabled and
interrupt continued frame transfer. The driver notes that underrun can turn
the display blue. Use optical evidence on hardware to identify the cause of
a given flash.

`LCD_DSI_ISR_HANDLER_IN_IRAM` selects code placement. The BOE profile also
uses Kconfig `select LCD_DSI_ISR_CACHE_SAFE` to keep the interrupt runnable
with cache disabled and place driver objects in internal RAM. IDF then
selects `DW_GDMA_ISR_IRAM_SAFE`. Kconfig selection also applies to cached
`sdkconfig` files in the canonical build.

The LVGL adapter also needs these guarantees.

- Allocate the DSI callback context and framebuffer queue nodes used by the
  ISR with `MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT`. Ordinary `calloc` can
  fall back to PSRAM under pressure.
- Explicitly place ISR mode checks and task-notification helpers in IRAM.
  Force inline the small presentation tracker helpers.
- Keep pixel framebuffers in PSRAM. Retain PSRAM frequency, DSI timing, and
  the normal backlight behavior during writes.

### Disable the backlight and panel during activation reboot

The earlier sequence pulled the backlight low after the restart ACK drained
and again at the new application's entry point. The ST7701S remained enabled
when P4 stopped sending DSI because it had not received Display OFF.

`sv_board_boot_main_lcd_prepare_restart()` now disables the backlight and
waits up to 250 ms for the display lock to send Display OFF. If the panel
has not initialized, it only disables the backlight. On failure it logs
`SVDBG:RESTART display blank failed (...)`. The 500 ms ACK drain and 50 ms
delay after blanking remain in place. The OTA transfer and completion state
machine retain their behavior. This sequence covers activation restart
controlled by the normal application.

## Verification on hardware

Perform [Screen OTA](../development/ota.md) on V6 and observe flash writes
and activation restart separately. Record the stage at which a display
anomaly occurs. After restart, verify the target firmware version, running
partition, and boot health.
