# Screen LVGL Simulator

The desktop Simulator compiles the production Dashboard renderer, core
presentation, LVGL, fonts, and assets. It uses the same renderer
source manifest as ESP32-P4 and builds independently of the root ESP-IDF
project.

## Build and run

On macOS or Linux, install a host toolchain with a C11 compiler and C++
support, CMake 3.22 or later, and Ninja. Run this command from the SDK root
to build and open the Dashboard. ESP-IDF is optional.

```sh
sh tools/simulator/run_lvgl_simulator.sh
```

CMake checks for LVGL 9.4.0 in this order:

1. The path from `--lvgl-root` or `SLASHVIBE_LVGL_SOURCE_ROOT`. The flag
   takes precedence over the environment variable. The build reports an
   error if the supplied path is invalid or contains another version.
2. A matching `managed_components/lvgl__lvgl` in the current SDK checkout.
3. The official source archive at commit
   `c016f72d4c125098287be5e83c0f1abed4706ee5`, verified with SHA-256.

CMake uses an installed SDL2 from pkg-config or its CMake package when
available. Otherwise, it fetches SDL2 at commit
`fa24d868ac2f8fd558e4e914c9863411245db8fd`. The first build needs network
access for missing dependencies. Later builds reuse the downloaded sources
in `.build/lvgl-simulator` and can run offline. Use `--build-dir` to select
a different build directory.

On Linux, run the simulator from a graphical session. If CMake builds SDL2
from source, install the development packages for your X11 or Wayland session.

For an offline first build, use an installed SDL2 and a local LVGL 9.4.0
source tree.

```sh
sh tools/simulator/run_lvgl_simulator.sh --lvgl-root /absolute/path/to/lvgl-9.4.0
```

You can also configure and run the simulator directly.

```sh
cmake -S simulator -B .build/lvgl-simulator -G Ninja
cmake --build .build/lvgl-simulator
.build/lvgl-simulator/slashvibe_screen_simulator
```

When configuring directly, pass
`-DSLASHVIBE_LVGL_SOURCE_ROOT=/absolute/path/to/lvgl-9.4.0` to set the
override or `-DSLASHVIBE_LVGL_SOURCE_ROOT=` to clear a cached override.
The launcher sets or clears the override on every invocation.

### Markdown demo

The Markdown demo uses the same dependency resolution and its own
`.build/markdown-demo` build directory. Set `SLASHVIBE_LVGL_SOURCE_ROOT` to
use local LVGL sources.

```sh
sh tools/simulator/run_markdown_demo.sh
```

## Controls

| Screen or key | Behavior |
| --- | --- |
| List | Up/Down moves focus. Right or Enter opens Detail. |
| Mission Board | Up/Down moves focus. Right opens Detail. |
| Detail | Short Up/Down presses navigate sections. Holding for more than 250 ms scrolls continuously until release. Left or Escape returns. |
| Waiting Detail | The first option starts with the focus, except in an approval. Use Up/Down to focus a row. Enter confirms a single choice, toggles a multiple-choice answer, or activates Done or Back. Press `X` to skip when permitted. Right requests a Mac session when available. |
| Mac session | After Right, the Simulator confirms the takeover after 250 ms and shows the Host focus hint. Up/Down move the focus frame on the Screen only; the frame slides while a key is held, and past the top Up scrolls the outline. Left returns to the same Detail. `K` (KEY4), `C` (question changed or answered on the Mac), and `N` (disconnect) also end the session; `K` then opens the plugin switcher. |
| Plugin switcher | Press `K` or `4` (KEY4) to open the row on the current page. Press again for the 5 × 3 overview and a third time to close. In either view, arrows move focus, Return (KEY2) confirms the highlighted card and `3` (KEY3) cancels. Streaming starts after a simulated 120 ms round trip. KEY4 over a stream reopens on its card. `O` cycles through no catalog, one, four (default), eight and twenty plugins. Lyrics cannot start. Meeting, Music Player, Pomodoro and To-do have preview frames. |
| `W` | Simulate a host that reports Windows (`2B`), or switch back to Mac. Screen copy that names the computer follows it. |
| `S` | Open Diagnostics. Left, Right, or Escape returns to Mission Board. |
| `P` and `.` | Pause or resume the simulation clock. While paused, step forward 30 ms with `.`. |
| `R` | Reset the fixture or restart the automatic motion demo. |
| `D` | Switch between autoplay and manual inspection in the motion demo. |
| `T` | Cycle the current task through WORKING, DONE, WAITING, and ERROR without changing the page or selected task. |
| `M` | In List, update API, 5H, and 7D metrics and health state in sequence. |
| F1–F10 | Select empty, list, one-task, multi-task, done, working, loading, working-output, waiting, or error. |
| `I`, `U`, `V` | Select idle, unknown, or speaking, respectively. |

The `waiting` fixture simulates a three-question request. Pick a morning
plan, choose one or more afternoon activities and select Done, then
confirm an evening plan. Back restores the preceding question and its
saved answer. The afternoon question also allows skipping. The fixture
publishes snapshots locally and moves the task to Working after the last
answer. On a device, the Mac supplies the next snapshot and can request
completion of skipped questions.

## Deterministic captures and motion demo

Save one representative frame or the complete capture suite.

```sh
sh tools/simulator/run_lvgl_simulator.sh --scenario multi-task --capture-once-dir /tmp/slashvibe-screen-capture
sh tools/simulator/run_lvgl_simulator.sh --scenario multi-task --capture-dir /tmp/slashvibe-screen-captures
```

Scenarios include `empty`, `list`, `one-task`, `multi-task`, `done`,
`working`, `loading`, `working-output`, `waiting`, `error`, `idle`,
`unknown`, `speaking`, and `motion-reference`. The suite saves a stable
baseline and focus transitions at 0, 40, 80, 120, 160, 240, and 320 ms.
Other sequences use their own fixed timelines.

```sh
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator \
  --capture-motion-reference-dir /tmp/slashvibe-motion-reference
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator \
  --capture-waiting-flow-dir /tmp/slashvibe-waiting-flow
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator \
  --capture-token-roll-dir /tmp/slashvibe-token-roll
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator \
  --capture-host-focus-dir /tmp/slashvibe-host-focus
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator \
  --capture-copy-dir /tmp/slashvibe-copy
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator \
  --capture-plugin-switcher-dir /tmp/slashvibe-plugin-switcher
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator --motion-demo
```

- The motion reference advances from the first Working row to the fourth,
  switches the same `task_id` to Done, opens Detail, and returns to List.
  It then captures steady focus A and A-to-B keyframes at 0, 55, 110, 165,
  and 220 ms in Waiting Detail. Check that the document track and scrollbar
  thumb stay in place. Keep only the reference frames needed for review.
- The Waiting capture prints one `WAITING_FOCUS` line per check of the first
  option focus: on opening, on the next question, in place of Working, below a
  long question, and never for an approval without a move down.
- The Waiting capture checks forward, Back, Skip and Done transitions,
  an empty selection, a long Other transcript, and the open-on-Mac prompt.
  It also injects a Mac completion snapshot and verifies that local answers
  pause while the draft stays intact. Add `--reduced-motion` to check
  the same flow without animation.
- The Host focus capture (`--capture-host-focus-dir PATH`) checks the
  Host focus hint: nothing changes before the Mac confirms, the enter order
  and 360 ms timing, the 120x72 frame at the right edge, frame movement without
  local scrolling, the outline scrolling once the frame is at the top,
  recording that keeps the session, the 260 ms exit for Left, KEY4, answered
  on the Mac, and disconnect, the frame color for Waiting, Working, Ready, and
  Idle with the status word keeping its color outside Waiting, and Left
  returning to the same Detail. A direct exit to Agent Monitor or loss of the
  workspace clears the hint and restores Waiting styles on the first frame.
  It prints one `HOST_FOCUS` line per check. The outline is a static demo
  fixture and does not reflect the Mac window.
- The plugin switcher capture (`--capture-plugin-switcher-dir PATH`)
  checks the 12/15 plugin switcher with the simulated host: KEY4 without a
  catalog keeps the old route; the row opens on the current page with the
  focused card centred; the row slides (200 ms) and wraps from three cards;
  the Can't start label; the 280 ms morph into the overview with focus kept;
  overview edges; KEY4 in the overview and KEY3 in the row back to the page it
  opened on;
  KEY2 into a plugin with the hold until the stream; KEY4 over a plugin;
  the Can't start page; KEY2 on Agent Monitor to the session list; KEY4
  during Mac control; one plugin; twenty plugins with the scrollbar and the
  one-row scroll; the 1500 ms stream wait; a page whose plugin leaves; and a
  withdrawn catalog. It also tests Return in both views, KEY4 during the
  stream wait, thumbnail reuse after a rebind, long names, the recording beam
  and firmware input routing with rotated and mirrored joystick settings.
  It prints one `PLUGIN_SWITCHER` line per check. Add
  `--reduced-motion` for the same flow without motion. The simulated host
  streams the real device screens of Meeting, Music Player, Pomodoro and
  To-do ([plugin previews](assets/plugin_previews/README.md)) and builds each
  thumbnail as the Mac does: the left 480 x 480 of the frame, scaled to
  224 x 224. The card shows that whole thumbnail scaled to 220 px in the row
  and 108 px in the overview. Other plugins have no frame yet and show their
  names. The Agent Monitor card shows a fixed drawing of the session list, with
  bars in place of titles; the top bar shows the session counts by state. The
  capture renames two sessions to Chinese titles and
  lists a plugin with a Chinese name, and checks that the list and label
  fonts, which fall back to the CJK font as on a device, have every glyph. Every card keeps a 2 px gray outline so it stands out from a black
  screen; the focus ring takes its place on the focused card, and a card
  that cannot start is drawn at 40 %.
- The copy capture (`--capture-copy-dir PATH`) checks platform-neutral
  Screen copy: the disconnected List text and both Detail placeholders,
  neither of which names the Mac. For Mac and Windows it then checks
  `Right to open on …`, `Completing on …`, `Check on …` and the
  `Open on …` title, that each fits its label on one line, and that the
  Host focus hint keeps the app name.
- The token capture records API, 5H, and 7D at 0, 85, 170, 190, 210, and
  230 ms. It exercises four changing slots, up to eight glyph nodes,
  serialized metric updates, and final values.
- The motion demo loops through List, three focus moves, WORKING to READY,
  Detail, and List. The title bar shows each stage. It uses the existing
  semantic input and fixture without changing renderer or protocol behavior.

Select one capture mode or `--motion-demo` per invocation. The baseline
suite covers scrolling in both Detail directions, Diagnostics navigation,
OTA at 0%, receiving, restart preparation and cancellation, and the actual
Recording, Transcribing, Transcript Ready, and Failed phases. It also
covers DONE, WORKING step/loading/output variants, WAITING choices,
ERROR with a heading, IDLE and UNKNOWN Detail, and History at top, middle,
and bottom. The Detail viewport clamps scrolling and consumes each
`scroll_intent_sequence` once.

The fixed-clock boot sequence uses source brand assets. The cyan slash fades
in at 0–600 ms and the full wordmark at 600–1400 ms. Once ready, the brand
fades to black at 0–300 ms and the app fades in at 300–600 ms.

## What to verify on hardware

The Simulator projects fixture `sv_app_workspace_t` data through
`dashboard_core` into `sv_dashboard_render_state_t`. DONE is the display
label for `SV_APP_TASK_CHECK`. IDLE and UNKNOWN use
`provisional_current_style` with the task state and Mac-projected text.
History uses the bounded `working_history`, and Speaking uses
`voice_phase` and `voice_transcript`. WORKING Detail displays the steps
and body it receives. The empty-task capture checks that its body stays
empty across frames.

The current render state cannot independently hide the ERROR output heading
while retaining the task header, as in one historical Figma variant. An
empty task title exercises the generic fallback.

OTA and Recovery visuals are `provisional_legacy`. Production owns the OTA
phase, partition writes, 2% throttling, display power, and reboot outcomes.
The shared renderer consumes bounded presentation snapshots and maintains
one retained LVGL tree.

The Mission Board references are the three approved 2026-08-28 images.
The motion reference sequence uses 240 ms row focus,
320 ms selection transfer, 220 ms scrolling and content transitions,
and fixed-point easing. Detail enters in 400 ms and exits in 410 ms.
The Mission Board header metrics and selected title use 22 px and 28 px
fonts generated from Space Grotesk 700. Compare the real RGB565 panel on
hardware as SDL, the display driver, and font rasterization differ.

## Recording animation preview

Space starts or stops simulated recording from any page. `G` cycles muted,
soft, normal, and loud input. `M` remains the metric shortcut. A global
recording can start on an empty list and continue into Detail without
restarting the animation. After the indicator drops and expands into a
green waveform, pauses in speech preserve the same session.

```sh
sh tools/simulator/run_lvgl_simulator.sh --scenario multi-task
sh tools/simulator/run_lvgl_simulator.sh --capture-voice-beam-dir /tmp/recording-beam
```

The preview uses the production recording runtime and shared
`widgets/voice_beam` with simulated volume. Pass `--reduced-motion` for the
static waveform used by the device configuration. Boot and OTA suspend
the overlay, which applies the latest recording state when it resumes.
Page changes and task ownership changes preserve the global feedback.
