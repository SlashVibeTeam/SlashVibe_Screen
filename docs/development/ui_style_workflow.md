# UI style development

The production renderer lives in
`apps/dashboard/components/slashvibe_dashboard_lvgl`. The desktop Simulator
and ESP32-P4 adapter compile the same renderer, including pages, widgets,
layouts, and animations.

## Where to make changes

- `apps/dashboard/components/slashvibe_dashboard_lvgl/internal/slashvibe_dashboard_lvgl_style_catalog.h` defines geometry for the visible area (`sv_screen_geometry.h`), colors, radii, spacing, opacity, and effect parameters.
- `apps/dashboard/components/slashvibe_dashboard_lvgl/pages/slashvibe_dashboard_lvgl_renderer.c` owns the retained page tree, presentation of visible state, and page layout.
- `apps/dashboard/components/slashvibe_dashboard_lvgl/widgets/slashvibe_dashboard_lvgl_effects.c` implements status lights, focus outlines, gradients, and other reusable effects.
- `apps/dashboard/components/slashvibe_dashboard_lvgl/motion/` contains replayable page, focus, working, and boot animations.
- `apps/dashboard/assets/renderer/` contains the source and generated provider, status light, Detail, and wordmark assets.
- `apps/dashboard/pages/slashvibe_dashboard_lvgl_adapter.c` binds the P4 root, fonts, ticks, reduced motion, and semantic input callbacks.

## Ownership

- Keep business state, actions, and render state in `slashvibe_dashboard_core`.
- The shared renderer creates and updates LVGL objects. The UI executor owns the production composition.
- Keep the renderer independent of HostLink, USB, OTA, audio, NVS, BSP, and vendor SDKs.
- Keep workspace, page, focus, scroll, and token expansion state in their existing owners.
- Resolve provider assets through the shared registry.
- Keep the provisional markers for fonts, animation parameters, and fallbacks pending Figma approval.

## Verify

- Run `git diff --check`.
- Run `tools/simulator/run_lvgl_simulator.sh --scenario multi-task --capture-dir <dir>`.
- If dependencies of the production adapter or components changed, run the [firmware build](../../README.md#3-build-the-firmware) with ESP-IDF `v5.5.4`.

Use the same task data in the Simulator and on V6 to compare long-title
truncation, mixed-language wrapping, and task identity and focus during
List–Detail transitions. In both standard and reduced-motion modes, check that
scrolling and animations settle after navigation or disconnect.

- In Waiting, verify rapid choice changes, forward and back navigation between
  questions, and focus and target question when a new snapshot arrives mid-transition.
- In Token, verify API, 5H, and 7D changes, including digit growth, simultaneous
  updates, and settling after interruption.

Use simulator captures to check layout, clipping, motion continuity, and
digests. Measure panel color, backlight, DSI refresh, physical joystick,
frame time, and memory use on V6. Release CDC ownership from the Mac app and
serial tools before standalone capture, then restore the product connection.
[Simulator controls and scenarios](../../simulator/README.md)
