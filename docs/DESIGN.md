# Screen Interface Design and Implementation Boundaries

This document describes Dashboard pages, hardware interaction, and rendering ownership for SlashVibe Screen. Last reviewed on 2026-11-25.

## Pages and implementation entry points

Users browse the Mission Board on a screen with 755 × 480 visible pixels using the joystick. After opening a task, they can read the current details and history on the same page. The top bar fixedly displays the Token metrics. Diagnostics provides device diagnostics, and device settings are edited by the Mac App and synchronized to Screen.

| The content to be verified | Repository entry |
| --- | --- |
| How page, focus, and task status are mapped to screens | [Dashboard Presenter](../apps/dashboard/components/slashvibe_dashboard_core/slashvibe_dashboard_core_presenter.c) |
| List geometry, status colors, and selection boxes | [LVGL style constants](../apps/dashboard/components/slashvibe_dashboard_lvgl/internal/slashvibe_dashboard_lvgl_style_catalog.h) |
| Page creation, switching, and refreshing | [Shared LVGL renderer](../apps/dashboard/components/slashvibe_dashboard_lvgl/pages/slashvibe_dashboard_lvgl_renderer.c) |
| How to review the layout and animations on the host | [UI Modification Workflow](development/ui_style_workflow.md) · [Simulator Instructions](../simulator/README.md) |

## Brand
- Personality: precise, calm, responsive, technical without looking like a diagnostic console.
- Trust signals: stable hierarchy, legible status, deterministic joystick behavior, restrained audio and motion feedback.
- Avoid: ornamental density, oversized badges, ambiguous controls, linear or abrupt transitions, audio-only state communication.

## Product goals
- Goals: make current task/provider state readable at a glance; make every joystick action predictable; preserve selection and reading position through live updates; keep device settings on the Mac.
- Non-goals: account management, provider credentials, microphone setup, or firmware orchestration on the embedded screen.
- Success signals: users can navigate, respond to a waiting task, and return without losing context; visual and audio feedback agree with the stored state.

## Personas and jobs
- Primary personas: SlashVibe device users operating the screen through a compact joystick and hardware buttons.
- User jobs: inspect tasks, open task details, understand token/provider state, and diagnose the device. Device settings are adjusted in the Mac App and synchronized to Screen.
- Key contexts of use: short glances, hardware-only input, limited screen area, active host synchronization, occasional OTA updates.

## Information architecture
- Primary navigation: bounded top-level page sequence; no wraparound at the ends.
- Core routes/screens: boot -> Mission Board -> unified Detail/History document; Diagnostics remains a bounded secondary surface. Production navigation has no Settings, standalone Context, or Token-detail route.
- Content hierarchy: page identity first, current task/provider state second, older History above current Detail in one document coordinate, then selectable waiting controls and diagnostic detail. `detailContextItems` remains wire-compatible data only and does not create a page.

## Design principles
- Preserve context: transitions cover the source before removing it, and selections follow stable item identity through list updates.
- Make control type visible: values look like values; subpage commands use a right-facing chevron; disabled states never masquerade as active controls.
- Use feedback in layers: visual state is authoritative, motion explains change, sound confirms but never carries meaning alone.
- Separate intent from presentation: business state produces semantic UI actions,
  feedback cues, and transition requests; LVGL views render those values and
  never persist settings, choose task priority, or synchronously play audio.
- Tradeoffs: prefer deterministic hardware interaction and native-size readability over showing more information at once.

## Visual language
- Color: Use the semantic colors in the LVGL style catalog; the colors for WAITING, WORKING, DONE, and ERROR states also drive the status lights, text, and corresponding selection boxes. Cyan is only used as a semantic color for tags like WORKING, and is not used as a global focus color to represent task states.
- Typography: native-size LVGL fonts; titles establish page identity; row labels and values remain readable at 800 x 480 without crowding capsules.
- The list is displayed in four rows. Each row starts at x=30, with a width of 740 px and a height of 80 px. The starting point of adjacent rows is separated by 98 px.
- Shape and focus: Mission Board uses a fixed `740 x 80 px` row with a `12 px` radius and a `2 px` opaque semantic border. The outer `5 px` band contains five concentric `1 px` premixed RGB565 steps that brighten toward the edge. The main border carries the left-to-right brightness change, and the halo only fades radially. Focus movement reuses these layers without wide gradient redraws, software box shadows, or broad alpha blending. The narrow left marker remains separate from the full selection outline.
- Motion: non-linear ease-in/ease-out; short state transitions; reduced work during rapid focus movement. Changes in the Mission Board viewport and selection-frame take 180 ms with ease-out, selection text crossfades take 140 ms with ease-out, and detail transitions take 220 ms. Every task state uses the same status-lamp geometry and pure-white center; its halo remains in the same color family as the status text and uses a shared visibility range. Navigation focus never changes the lamp's color or geometry. The selection box uses a static pre-mixed fluorescent color band, without running cycle breathing; list status indicators also do not run infinite rotation or breathing animations. Page transitions use a shared direction-aware transition request rather than page-specific animation code. The LIST-to-DETAIL transition moves the destination in from the logical forward edge with ease-out; the return transition moves the current page toward that edge with ease-in. Detail/History scrolling preserves one stable page shell.
- Imagery/iconography: simple geometric indicators. Use `>` as the current glyph-safe subpage affordance when a dedicated chevron asset is unavailable.

## Components
- Reuse lists for fixed tasks, status lights, and selection boxes. The top fixed metrics bar displays usage or costs by provider.
- Dashboard The configuration map input submitted by the device is responsible for the Diagnostics navigation, Token metrics, asynchronous beeps, as well as page and content transitions. The Context payload is compatible with protocol parsing.
- Variants and states: default, focused, editing, active toggle/value, navigation command, disabled. A focused task row retains its semantic status color and includes a matching fluorescent selection box. The INPUT/APPROVE detail requires a valid host-projected question/permission summary, along with 2-4 stable options; malformed or absent details use the explicit Mac handoff page and never include generic reply content.
- Token/component ownership: dimensions and colors remain in existing UI tokens/styles; audio preset data belongs to `board_audio_diag` rather than the view.

### Token metrics contract

- August 28, 2026. Three confirmed screenshots of the Mission Board are used for visual comparison. Local copies are located in Git-ignored areas.
  `design_refs/user_exports_2026-08-28/`.
- For the fixed `755 x 480` visible area, use `63 px` dark gray header bars.
  `9 px` is the black gap, the list starts from `y=72`; the bottom `y=459..479` always covers the `21 px` pure black foreground bar.
- Token metrics are non-focusable and non-expandable top-level information items. They can display a maximum of two providers as allowed by the protocol.
  One metric uses the left-side logo anchor; two metrics use the consistent left-right logo anchors, without moving according to the numerical width.
  Only the logo is shown, and the name of the provider, `HOT/SAFE` logo, or card background are not displayed.
- The Codex API fees are displayed as `logo + API + value`. Claude's five-hour subscription is displayed as
  `logo + 5h + primary + 7d + secondary`; both percentages come from the structured metric of the Host.
  The Screen does not hardcode numerical values. Other billing types use the same fixed format and retain bounded degradation descriptions.
- Each text segment is first condensed using a pure display formatter, and then arranged horizontally using the LVGL font size. The normal size is 24 px.
  The font size of the metrics should be reduced to 18px when the entire group exceeds the provider's font width. It should not scroll, break lines, or cover adjacent logos.
  Or cut down the monetary values. The health status is only represented by numerical colors, while the identity is represented by the logo.
- The protocol continues to use the existing `Token Metrics V1` row, without adding any wire fields or versions.
  `TokenMetric -> TokenMetricPresentation` is owned by the Dashboard presentation layer; HostLink
  Only the data is decoded. The LVGL retained widget only consumes the already formatted fixed segments. The updates only modify the existing label/style.
  During runtime, no objects are created, nor is any memory allocated.

## List ordering and attention focus

- For full snapshots and incremental updates with `order`, the order specified by the host is used. When `order` is omitted, the relative order of existing tasks is preserved, and new tasks are added in the order of operations. Explicit order omissions, duplicate tasks, or tasks with unknown identifiers will result in the rejection of the entire snapshot. Read-only and focused states do not change the directory order.
- The production Session task pool can contain up to 32 entries. For compatible inputs without a global directory, Dashboard local freshness sorting will still be used, with a maximum of 8 fresh tasks maintained. The list is rearranged based on stability `task_id`, maintaining focus and scrolling to the target in four-row viewports.
- When the READY state is connected, paused in the list, there is no active voice mask, and the focus is idle for 5 seconds, the unread notifications can be automatically focused. THE WAITING state takes precedence over READY, and notifications in the same group are processed in the order they are enqueued. Focus delay occurs for input and continuous joystick operations.
- Just focus automatically, moving the focus and updating the read status only after viewing or processing. The focus remains until the current reminder is still valid and unread. For details, return to the current task first. Read READY is displayed as IDLE, and WAITING is still operable. If a cross-window request fails, it will be retimed, and the original focus can be restored when the old task can still be located.

  [Task pool](../components/sv_hostlink_tasks/src/task_pool.c) · [Focus logic](../apps/dashboard/components/slashvibe_dashboard_core/slashvibe_dashboard_action.c) · [Test index](../tests/README.md)

## Accessibility
- Target standard: hardware-operable and visually unambiguous within embedded constraints.
- Keyboard/focus behavior: Up/down movements of the joystick move the focus or scroll the unified Detail/History document; pressing confirms/activates; horizontal actions are page contracts (for example, Detail uses logical left to return, while WAITING Detail logical right is a no-op and non-WAITING Detail may request a Host session handoff). Every production Dashboard surface consumes the same logical directions produced from the committed joystick mapping. Directional mapping occurs exactly once at the controller boundary before page dispatch; no page handles a raw directional exception. A Detail handoff is the semantic `OPEN_HOST_SESSION` interaction action carrying the rendered task ID and snapshot sequence; raw RIGHT is never a Host jump signal. Only when the open action has entered the HostLink pending queue, does the controller record the same group of task/snapshot; when Detail transitions back to List, it consumes this state with `RETURN_HOST_SESSION`, and the pending slot can be retried up to 64 times during its brief occupation. `ENTER`, `ESC`, and non-directional keys remain unchanged due to rotation.
- Waiting question focus: a new question opens with its first option focused, so KEY2 can answer without a move. KEY2 is ignored for the first 300 ms, so that a press meant for a question just answered on the Mac does not answer the next one. While that row is below the viewport nothing has the focus; it takes it when scrolling shows the whole row. Up from the first option returns to the question. An approval opens on the operation and needs a move down before KEY2 can allow it.
- Contrast/readability: focused rows and active values must remain distinct in RGB565 output; navigation arrows use primary/dim text contrast rather than a filled value capsule.
- Screen-reader semantics: not currently available on the embedded LVGL target; labels and state remain explicit for simulator inspection.
- Reduced motion and sensory considerations: sound effects are optional; all confirmations and errors have visual equivalents; motion must not loop unnecessarily.
- Sound never blocks the LVGL task. Navigation, confirmation, cancellation,
  boundary, attention, ready, and error cues are short asynchronous requests;
  repeated focus or state events are rate-limited and coalesced. Voice capture,
  USB audio streaming, and OTA suppress all optional audio cues. PTT and UAC
  streaming are separate runtime inputs and must never populate each other's
  suppression field. Error remains
  the highest-priority cue only when audio is available; it remains visually
  explicit while an exclusive audio data plane is active.
- Feedback runtime collects the running states of HostLink PTT, USB audio, and OTA, and combines them.
  Suppression is handled by a pure logical Feedback Service; the Dashboard Controller does not rely directly on these.
  The data plane also does not bypass the existing asynchronous audio queues.

## Responsive behavior
- Supported breakpoints/devices: fixed 800 x 480 panel. The cover leaves 755 x 480 visible from the left edge; pages stay inside it and the other 45 columns stay black. `sv_screen_geometry.h` holds the width, an estimate from the cover drawing until a sample is measured. The simulator uses the same layout, and its captures fail if a page draws behind the cover.
- Layout adaptations: no desktop reflow; content must fit native size and scroll only where the page contract permits.
- Touch/hover differences: none; focus and activation are hardware-input states.

### Simulator Animation confirmation mode

- The goal is to allow product/designers to review the implemented animation paths without having to memorize hidden shortcuts. This mode is exclusive to
  Host simulator, does not enter the Screen production composition, nor does it add protocols, service states, or LVGL
  overlay。
- `--motion-demo` Use the official `motion-reference` fixture and shared renderer for loop-based display: stable list,
  Three focus shifts, `WORKING -> READY` of the same stable `task_id`, List -> Detail, Detail -> List.
  Proper pauses are reserved between different stages. The window title displays the current stage, pause, and manual takeover methods; the actual screen remains clean.
  800 x 480 production viewport, for direct comparison with reference videos.
- `P` Pause/resume of the controlled clock, `D` switching between automatic demonstration and manual inspection, `R` replay from the first stage. Manual mode continues.
  Use the direction key and `T` to input, without creating a second set of semantic inputs. The demonstration loop only calls the fixture API and the existing semantic inputs.
  Advance the business status without relying on animation completion callbacks.
- During acceptance, at least the following aspects should be observed: the focus box moves continuously without ghosting; the focus is not lost when READY is changed; the two-way page transition maintains the task.
  Identity; there is no continuous animation after each "settle". The certainty of the "capture suite" remains an automated evidence, with automatic demonstrations.
  Only for manual verification, it cannot replace the actual performance of the access control system.

## Interaction states
- Loading: preserve the current page shell and indicate state changes without blanking the source page.
- Empty: retain page identity and a clear empty-state message.
- Error: use semantic error color and optional error tone; keep recovery/navigation available.
- Success: brief visual confirmation with optional sound.
- Disabled: dim the value and prevent entry; do not show active styling.
- Offline/slow network: once projection freshness expires, stop presenting the
  unavailable snapshot and surface the disconnected empty state. Ping/Pong,
  ACK, and other control traffic must not restore task data; only a newly
  committed full Snapshot restores the projection and its Host selection.
- Waiting: render the host-projected question or permission choices. If the interaction cannot be completed on-device, show `Open on Mac`/`Keep waiting`; if the wire detail is malformed, show `Waiting for a response on the Mac.` and `Open this task on the Mac to continue.` without inferring an answer or state transition.
- State changes: a task-state transition is detected by stable task ID plus old
  and new semantic state, never by repaint frequency. INPUT/APPROVE, READY, and
  ERROR may request distinct attention cues; RUN, IDLE, reconnect, reorder, and
  duplicate snapshots do not repeatedly sound. The selected row frame remains
  stable while its status label and meteor fade out for about 90 ms and the new
  state fades in for about 110 ms.

## First-activation tutorial

P4 enters the selected application after the official screen is turned on. Dashboard displays the actual task, P4 delivers keys, shakers, and navigation feedback by the original channel. The panel has removed the text of the teaching rendering, replaying commands, and quickshots for `sv_onboard`. HostLink returns without support. [HostLink session](../components/sv_hostlink/src/session/slashvibe_hostlink.c)

The teaching process is initiated by Mac after the official firmware is confirmed and the device is activated for the first time.

## Custom prompt sound assets (implemented, pending actual implementation acceptance)

- Screen Only accept standardized assets: mono, 32 kHz, signed PCM 16-bit little-endian.
  The length of Startup is up to 5 seconds (320000 B). The length of Attention, Ready/Complete, and Error is up to 3 seconds.
  (192,000 B); The upper limit of V1 is fixed by the protocol, Mac is preserved before transmission
  Perform decoding, resampling, and boundary verification.
- V1 has four fixed event slots: Startup, Attention, Ready/Complete, Error. Each slot is
  Switch between Built-in and Custom options. The current global `sound_effects` / `startup_sound_enabled` is responsible for Off.
  For navigation and boundary sounds, continue using the built-in short sounds to avoid affecting input response due to high-frequency assets.
- Custom sound effects reuse the existing asynchronous Feedback Service, priority, and Voice/UAC/OTA suppression. LVGL
  Both HostLink and the settings service do not play PCM directly.
- Asset transfer is an independent, reliable, and cancellable HostLink transaction, utilizing a unique CDC owner and serial writer.
  OTA Once activated, the upload will be aborted by the existing writer fencing. No expansion of the existing one is allowed.
  Keep the 36-byte CONFIG payload and the existing reader and writer. Agree
  on the wire contract and capability before enabling the product entry point.
- `storage` The partition reserves A/B dual banks for each fixed slot; uploads only erase inactive banks, with a length similar to SHA-256
  After the verification is successful, switch to the active bank with NVS metadata-last. If it fails, is canceled, or the power is turned off, continue to use the previous valid asset.
  HostLink session reet, new upload, cleanup, and Voice grab will terminate the unsubmitted transaction. Screen does not save Mac
  The file path is also not dynamically decoded in the container.

## Waiting questions and back navigation

- The Dashboard projects the question and its controls from the host snapshot.
  The adapter adds a local Back row when the question allows it. Multiple-choice
  questions also have a Done row. Both rows sit outside the answer bitmap.
- KEY2 confirms a single choice, toggles a multiple-choice answer or activates
  the focused Back or Done row. KEY3 skips a question when permitted. A
  rightward joystick movement requests the original Mac session. While the Mac
  completes missing answers, the Dashboard pauses local answer input.
- The host confirms progress with a snapshot. Keep the draft when submission
  fails or its result is uncertain. Match answers by option ID and kind across
  refreshes. [Waiting controls and compatibility](development/cross_device_protocol.md#waiting-questions-and-controls)

## State transition animation

- For business snapshots, atomic commits are allowed first, and animations only display the results; use stable `task_id`, `waiting_id`, `option_id`.
  Identify objects with `token_id`. Use latest-wins for rapid updates. Do not derive identities based on text or array subscripts.
- For pages/content/lists/selected/feedback, use the existing channel and priority. The token micro-effect should not block input, whether off-screen or
  Settle immediately if preempted by a transaction with higher priority; no additional HostLink wire fields or secondary state machines are added.
- Reuse existing LVGL objects across frames. Check page exits, disconnects, and reduced motion using the [UI style verification procedure](development/ui_style_workflow.md#verify).
- Reuse existing production path with page channel:
  For the same state of `task_id`, change the word and color, and keep the focus box on the same line; when entering the Detail, the page channel takes over.
  When returning to the list, the focus of the original task should be restored. For quick updates, follow the latest-wins approach; it is not possible to create a second set of animation state machines.
- Static glow profiles should not occupy the periodic controller. If the min/max opacity is equal, the tick must be no-op.
  Avoid permanent invalidation of the 740×80 selection area without any visual changes after the operation.
- `focus_motion` is a one-time logical transaction clock, and both render/tick must converge through the track sample; only reading is allowed.
  The progress cannot be considered as completed. After any focus task is completed, the Mission Board's logical, periodic, and
  All animated controllers must be reset to zero; the lifecycle test covers 128 repeated focus changes.
- `SV_APP_TASK_CHECK` is displayed as `READY` in the Screen user interface, maintaining the existing enum and wire semantics.

## Global voice presentation contract

- Mac/Host projection is the business true value of Voice phase; Screen does not depend on local timers, the number of audio packets, or
  Page state progression in the Voice lifecycle.
- V1 is only displayed in `LISTENING` and `RECORDING` as a global Aurora; Mission Board, Detail,
  On pages such as History and Diagnostics, the Voice overlay is not owned or destroyed, and only serves as underlying content.
- `TRANSCRIBING`, `TRANSCRIPT_READY`, `SUBMITTING`, `FAILED` do not display status descriptions.
  Transcript text or separate page. The wire phase, decode, owned transcript buffer, and event interfaces continue.
  Retain the elements, so that they can be re-bound and presented later without compromising protocol compatibility.
- The display priority is fixed at `Boot/OTA > blocking system modal > Voice Aurora > page`.
  When the system takes priority, Aurora will immediately hide the element. When the display is resumed, the latest Host phase will be synchronized and projected first, and then a decision will be made on whether to re-display the element.
  Do not flash back past the expiry date before the grab.
- `slashvibe_voice_aurora_runtime` is the only owner of the Voice overlay, and it is only updated within LVGL/UI tasks.
  Only data is published for HostLink, USB, and audio tasks; direct operations on LVGL are not performed.
- The canvas, lookup table, and acceleration resources of Aurora are prepared once during the startup phase, even when the interface is still covered by the branding layer; first PTT
  Only switch the visibility and animation targets. No responsibility for resource creation is assumed. When fully hidden, the runtime only synchronizes the animation clock, without generating any content.
  New frames are used to avoid sudden transparency changes after initial triggering or long periods of inactivity.
- `CONFIG_SLASHVIBE_UI_REDUCED_MOTION` is the single reduced-motion source of the current firmware profile.
  This option ensures that both the shared renderer and Voice Aurora are constrained. This feature is disabled by default and does not expand the Screen CONFIG wire; resources
  If the allocation fails, it degrades to a stable, lightweight recording border, without affecting navigation, HostLink, or the audio link.

## Content voice
- Tone: concise, factual, device-oriented.
- Terminology: use user-facing nouns (`Startup Sound`, `Diagnostics`) and short preset names.
- Microcopy rules: avoid verbs such as `OPEN` when the control shape already communicates navigation; keep values short enough for native-size display.

## USB Device and display/audio ownership

- The composite device consisting of normal V6 Dashboard is installed by the BSP. CDC is streamed decoded by a single reader to HostLink, and the complete frames are serialized using BSP write locking. Settings, device services, and OTA share this connection.
- The vendor receives a full-screen JPEG. The UI task buffers after borrowing DSI, the JPEG worker decodes it, and the UI task then submits the panel. When the stream is terminated or the application enters OTA, first, the in-transit decoding and panel transfer are completed, and then LVGL is resumed.
- UAC2 Two-way audio is activated by the independent AudioStreaming interface in 32 kHz monochannel S16. Retrieving `sv_mic` I2S reader and PCM frame pool playing by UAC Mission to board I2S, CDC Delivery of voice keys and audio echoes.
- V6 ships fonts, UI assets, and sounds inside the application. The normal application provides CDC maintenance and A/B OTA. Blank boards, older partition layouts, and recovery after both slots fail use [standard ESP-IDF ROM flashing](development/rom_flash_v6.md). See the [cross-device protocol](development/cross_device_protocol.md) for link ownership and capabilities.

[USB Device Implementation](../components/bsp/src/usb_device/) · [HostLink Implementation](../components/sv_hostlink/)

## Implementation constraints
- In the framework/styling system: Formal firmware, testing, and release evidence are strictly represented using ESP-IDF and `v5.5.4`; interfaces use LVGL 9 and RGB565. Business behaviors must be reproducible by the simulator.
- Device settings are edited by the Mac app, with the `sv_settings` of Screen responsible for application and persistence. Dashboard reads the submitted wheel mapping.
- Feedback architecture: replace diagnostic event names at the UI boundary with
  semantic cues such as `NAVIGATE`, `ENTER`, `BACK`, `CONFIRM`, `CANCEL`,
  `BOUNDARY`, `ATTENTION`, `READY`, and `ERROR`. A bounded asynchronous audio
  queue retains each semantic cue identity and its feedback-domain priority
  until the worker maps it to a diagnostic tone. The feedback domain is the
  single owner of cue priority; the queue owns rate limiting, deduplication,
  audio ownership checks, and codec restoration. The view emits no tones
  directly.
- Transition architecture: a bounded transition coordinator owns channel,
  priority, duration, easing, cancellation, and completion. Channels are page,
  list-row, content, selection, and feedback. Page motion outranks row/content
  micro-motion; selection remains responsive. A new event samples current
  visual values and converges to the newest target instead of queuing animation
  chains. Detail replacement completion is additionally bound to the active
  LVGL animation target pointer, so an older completion cannot finish or delete
  a newer replacement. No transition allocates LVGL objects per frame.
- Dashboard Status ownership: HostLink is only responsible for protocols, sessions, reception, and transaction submission; the complete and confirmed projection is deeply copied and atomically published by `SnapshotStore`. `large_dashboard` Captures its own workspace from stable snapshots, and converts the Host updates, as well as interactions such as pages, focus, details, return, TOKEN, scrolling, etc., into actions. The Model State in `slashvibe_dashboard_core` is the only true value of Dashboard production actions, and the Presenter generates its own RenderState only from this State. UIExecutor is the only production entry point for RenderState into the legacy LVGL controller/view, which serves only as an execution backend. Host capture uses pre-allocated double buffering to handle nested text, and the State and RenderState are deeply copied from each other. The controller only retains pointers to the current RenderState projection, without retaining Retention copies. These large blocks of storage are allocated only during the initialization phase, and the running reducer, Presenter, capture, and UIExecutor do not have dynamic allocation.
- The Session task directory inherits from the `order` submitted by the task pool. The Dashboard list window and the up and down navigation share the same directory order. The page focus is saved according to the stable `task_id`.
- Display ownership: debug-image can only be acquired with display ownership in the `NORMAL` phase of `display_lifecycle`. When its full-screen overlay is visible, Dashboard sync/tick is paused and touch is absorbed. Binary/text OTA begin operations must first release the ownership of debug-image. If the release fails, OTA fail closed. Dashboard, debug-image, and OTA should not have concurrent LVGL owners.
- Context compatibility: Mac can continue to send context/subagent data within bounded `detailContextItems`, Screen remains compatible with decoding, ownership, and V5 payloads. However, the current product does not render independent Context pages, nor do it include these fields in the navigation. This compatible data must not alter task identity, HostLink state, selection, or page lifecycle.
- Design-token constraints: extend existing tokens and component styles before adding new styling layers. Compact token counts use at most three significant digits and uppercase `K`, `M`, `B`, `T`, then `Q`; rounding carries into the next unit instead of producing values such as `1000K`, and the fixed metric slot must fit the widest formatted value plus suffix without clipping.
- Performance constraints: avoid per-frame allocation and expensive layout work during animation or focus movement. Draw the Mission Board focus frame directly on the fixed row slot; never animate or reposition a separate `740 x 80 px` translucent overlay. The viewport keeps the focused task in the second slot when possible and reuses fixed row objects by task identity while they translate between slots. Rows leaving the visible window must stop halo motion before becoming idle slots. Rapid focus changes continue from the current visual position, may restyle only the previous and next rows, and virtual-window remapping must remain no-op when visible content is unchanged.
- Host reconciliation: the list workspace selects one of two explicit presentation modes for every Host update. SNAP synchronously renders the latest workspace for first FULL, disconnect/reconnect, page return, a user window animation, a window shift, or a count jump larger than the visible window. RECONCILE is allowed only while LIST is visible in the same window and the Host sequence changed. It maps fixed row objects by stable task ID, translates retained rows for 240 ms, inserts from 24 px with opacity, and gives removed rows a short exit before recycling them. If no idle row object is available, it snaps instead of duplicating an object identity.
- Animation priority and coalescing: user focus/window motion and page transitions take precedence over Host reconciliation; Host row motion takes precedence over title/status micro-transitions. A new Host target finishes pending content callbacks, samples the current visual row position, and converges directly to the latest target rather than queuing animations. Every row-struct relocation must first finish title/status callbacks, and static labels must be rebound to their stable row-owned buffers after relocation. Complete row structs are copied only through the list view's fixed, LVGL-thread-owned relocation scratch; they must never be duplicated as arrays on the 8 KiB LVGL task stack or allocated in the render hot path. Status and title changes use 90 ms fade-out plus 110 ms fade-in without rebuilding row objects; same-kind indicator updates preserve meteor identity and never reset focus, selection, or halo ownership.
- Detail document: The "History" and current task details use the same bounded document coordinates. The first entry is positioned at the current detail; scrolling up to the end of the "History" still lands on the current detail. The page tag is only projected from the scroll position, without establishing a second scroll real value; when the Host snapshot is updated, the renderer only reports the geometric delta, and the core completes the reading-anchor rebase within the bounds.
- Detail content motion: same-task/same-state text changes preserve the shell,
  task identity, selected option, and scroll anchor. Replaced content fades out
  bottom-to-top for 90-120 ms before the newest content fades/reveals from
  top-to-bottom over 120-160 ms. State changes may use the 220 ms page
  replacement. Detail/History content motion uses the same non-linear family
  within the stable document shell. Rapid updates coalesce to the newest authoritative
  revision; they never replay every intermediate text payload.
  State replacement is completed by the bounded snapshot of the details page and LVGL `tick`: The state is only updated when a snapshot is received.
  Also, retain the old main content. Apply the latest snapshot all at once when the mask reaches full blackness, then fade in gradually. This swapping does not depend on the next iteration.
  For host rendering, no external task pointers are saved; updates during the transition use latest-wins. Titles are the same.
  Only the text of `task_id` is updated for scrolling, and it replaces directly when crossing tasks.
  The vertical anchors in the status header belong to the same content transaction: lead and the fade-out of the main text maintain the old anchors, only
  Only when there is a full-black swap, new anchors are applied together with the new text layout. The parent container is not allowed to move during character scrolling.
- Detail state transition: Use compact and bounded descriptions such as `Working/Done/Waiting/Error` for state terms.
  The main content blackout starts only after the character scrolling is completed; the meta on the right always uses the same font and is completed during the state word scrolling.
  One fade-in, replace, one fade-out. The blackout only covers the section body, without blocking the Header where the switch has already been made; new master.
  Only the content is exchanged when the mask becomes completely opaque. The History does not participate in this transition.
  The task titles at the top scroll only when the title text inside the `task_id` is changed. When navigating from a list to another task, it will not scroll.
  Display the new title, without inheriting the title transition from the previous task.
- History reading positioning: In unified mode, `detail_interaction.document_scroll_y` is the only scroll true value; the legacy `main/history` position is only used for compatibility projection. The renderer presents the content based on the bounded History array and the actual font line-breaking geometry of the current snapshot. It does not write back to HostLink or the task status, nor does it convert array indices into cross-snapshot identities.
- Compatibility constraints: preserve the existing NVS sound booleans; new preset values require bounded validation and safe defaults. The joystick calibration defaults to clockwise plus zero degrees, accurately maintaining the pre-calibration key map. The Mac synchronized new direction/rotation values are only committed when the Screen checksum is successfully persisted, and take effect from the next direction event; if it fails, the old mapping is retained.
- V6 Audio ownership: I²S capture has only one reader. UAC2 PCM is borrowed from the public frame pool and returned to the old frame after the stream is replaced. The status of the AudioStreaming interface is independently controlled by USB. The alert sound is controlled by recording, UAC playback, and OTA status gates.
- Test expectations: First, run the complete host/static/lifecycle suite, then build the V6 BOE release using ESP-IDF `v5.5.4`. The actual machine will only be used for representative acceptance tests: Mission focus/navigation, the Detail section will anchor the current content and allow navigation upwards to the History section. The Context payload will not generate pages. PTT will be tested during the first startup and the second short-click stop, as well as in the Boot/Aurora/OTA smoke scenario. Historical screenshots can be referenced offline, but their source code SHA will not be included in the current submission requirements. There is no requirement for 20/50 matrix tests, and the transmission time of framebuffer screenshots will not be considered as UI frame performance.

## Open questions
- [ ] Confirm final marketing names for startup-sound presets after physical speaker review / product / low impact.
- [ ] Decide whether a dedicated chevron glyph asset should replace the ASCII `>` after font-resource review / design / low impact.
