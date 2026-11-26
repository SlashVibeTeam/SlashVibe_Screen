# Shared Dashboard LVGL renderer

Screen firmware and Simulator share this renderer. List and Detail read
`sv_dashboard_render_state_t`. List shows token metrics at the top. Diagnostics reads six lines of read-only data.
Business status, input decisions, and diagnostic collection are the responsibility of the caller.

Visual basis:

- `design_refs/user_exports_2026-08-28/`: The current unique visual value of the Mission Board. Old Figma
  The Mission Board nodes, old local screenshots, and historical simulator frames are for traceability only.
- Working and Loading Detail use the checked-in renderer assets.
- Navigation and content motion follow the shared motion catalog.
- The current press `90ms`, state/focus `180ms`, content/scroll `220ms`, and page `240ms`
  The four cubic-bezier parameters have been frozen according to the local numerical contract; the page parameters that have not yet entered the contract continue to be marked.
  provisional。

The renderer must not rely on HostLink, USB, OTA, storage, audio, BSP, ESP-IDF runtime, or
Simulator is the header file. `CMakeLists.txt` uses `lvgl__lvgl` and
`slashvibe_dashboard_core` has been declared as a dependency by the `main` component of the root ESP-IDF;
production `large_dashboard` has been used with the main adapter and shared executor
renderer, no longer creating legacy view trees. The lifecycle of controller/input/focus is still managed by the existing mechanism
The business link is responsible for this; the actual RGB565 performance will continue to be considered as a hardware verification item.
`slashvibe_dashboard_lvgl_sources.cmake` is directly reused by Screen for the host Simulator.

The boundaries of the module are as follows:

```text
include/slashvibe_dashboard_lvgl.h          opaque facade + caller-owned storage
include/slashvibe_dashboard_lvgl_inspection.h  host debug snapshot value types
pages/slashvibe_dashboard_lvgl_renderer.c   lifecycle, routing, and top-level transitions
pages/*_page.c                              retained tree for each page
widgets/                                    task rows, provider cards, and Detail widgets and effects
internal/                                   renderer state and shared style catalog
assets/                                     semantic registry for wordmark, Detail, and provider assets
motion/                                     page transitions and retained-object animations
```

The public facade does not expose the page/widget's `lv_obj_t *`, cached arrays, or page capacity. Fonts and replaceables are not exposed.
The parameters for breathing/selected lighting effects are entered through the semantic font catalog and profile; generation symbols for assets.
Page Geometry and Motion Helper is only visible within the component.

Only the existing provider metrics are read by the Token metric bar, and no new business status is established. It cannot be focused or expanded.
Only use fixed logo anchors and horizontal text segments after measurement; the update only modifies the retained label/style, without creating new objects.

The selected state belongs to the retained selection-glow component corresponding to the fixed row. The component is located at `5 px`.
Use five independent `1 px` colors within the range, with a dark-to-light pre-mixed RGB565 concentric color scale, followed by a semantic color main edge.
Local highlights are used to represent the entire fluorescent layer. The halo only undergoes radial attenuation; the left side is brighter than the right side, as per the retained design of the main border.
For the use of horizontal gradient and left-corned coverage, it is necessary to avoid repeated rendering of the full-width gradient bar for each level of halo when the focus moves.
Do not use software-based box-shadow effects, wide transparent blends, or periodic breathing. The ribbon follows the semantic color of the task, and the selected box moves accordingly.
Only the geometry of the retained root and existing styles are updated. No new objects are created, and no memory is allocated. The compatibility profile remains intact.
The current product profile uses a fixed opacity. When not selected, the component will be hidden. For rows:
The `marker/status/title` slots are only set during the object creation phase, and changes in focus do not modify any sub-element coordinates.
The selection root is declared bounded with a 5 px outer drawing area via `LV_EVENT_REFR_EXT_DRAW_SIZE`;
`LV_OBJ_FLAG_OVERFLOW_VISIBLE` and this region jointly ensure that the outer field ribbon with four straight sides and rounded corners is not cropped.
The list shares the retained halo/core state with the detail; 1.8 times the core.
Optical sizes are controlled by a centralized token and do not require replacement of page materials.

For working details, display the shared title and activity instructions when there are no steps and responses. Leave the text area blank.
After receiving the content, the details page will be updated according to the existing steps or reply layout.

The Detail content uses a fixed viewport and bounded scrolling. The scroll intent is consumed only once per sequence.
List, Detail, and Diagnostics share the same object tree, tokens, motion, and semantic input callbacks. Keep LVGL.
single-writer。

The data path between modules in the "Detail" module is fixed as follows:

```text
sv_app_workspace_t snapshot
  -> bounded copy of Dashboard state
  -> bounded copy of sv_dashboard_render_state_t
  -> shared LVGL retained components
```

The `state/progress_text/reply_text/working_history/voice_phase/voice_transcript` of the task
Adopt the existing data model; the renderer does not retain the caller's pointer, nor does it add DONE or Voice business states.
The internal `CHECK` is only displayed as DONE in the visible layer. The page/scroll in the history is determined by
`sv_detail_interaction_t` management, renderer only through `sv_dashboard_lvgl_detail_bounds()`
Return the maximum scrolling limit of the currently retained content; The Voice panel is presented only according to the projection phase, and the breathing animation will not be affected
Change the phase.

The task header, section tabs, and the scrollbar on the right are directly displayed on the page root. The Main, History,
Context, Voice's retained center root was hung on the track that was cut and moved by the View.
Therefore, the scrolling of the text will not remove the title or the scrollbar. Timeline, scrollbar, and Voice light are all...
The detail page contains private retained widgets.

The caller will first follow with `sv_dashboard_lvgl_storage_size()` and
`sv_dashboard_lvgl_storage_alignment()` provides bounded storage, followed by
`sv_dashboard_lvgl_init()` Create objects; `sv_dashboard_lvgl_deinit()` Stop animations and
The timer, delete the retained root, and clear the private status. The same storage can be initialized again.
The renderer does not own nor release this storage. The render hot path only updates the cached text, colors, visibility,
Position and animation parameters.

`slashvibe_dashboard_local_input.h` is a semantic input boundary that does not depend on LVGL, for Simulator
The fixture/controller and renderer adapter are shared; they do not carry the workspace, protocol, or platform state.
