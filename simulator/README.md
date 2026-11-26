# Screen LVGL Simulator

The desktop Simulator compiles the production Dashboard renderer, core
presentation, managed LVGL, fonts, and assets. It uses the same renderer
source manifest as ESP32-P4 and builds independently of the root ESP-IDF
project.

## Build and run

Use the SDK's managed LVGL sources. Pass the location explicitly if the
current checkout lacks `managed_components/lvgl__lvgl`.

```sh
cmake -S simulator -B /tmp/slashvibe-screen-simulator-build -G Ninja \
  -DSLASHVIBE_LVGL_SOURCE_ROOT=/absolute/path/to/managed_components/lvgl__lvgl
cmake --build /tmp/slashvibe-screen-simulator-build
/tmp/slashvibe-screen-simulator-build/slashvibe_screen_simulator
```

The launcher configures and builds the desktop target from the SDK root.

```sh
sh tools/simulator/run_lvgl_simulator.sh --scenario multi-task
```

Set `--lvgl-root` or `SLASHVIBE_LVGL_SOURCE_ROOT` to select a different
matching LVGL checkout. The launcher looks only at the supplied path or the
current checkout. CMake uses system SDL2 from pkg-config or the CMake package
when available and otherwise fetches commit
`fa24d868ac2f8fd558e4e914c9863411245db8fd`.

## Controls

| Screen or key | Behavior |
| --- | --- |
| List | Up/Down moves focus. Right or Enter opens Detail. |
| Mission Board | Up/Down moves focus. Right opens Detail. |
| Detail | Short Up/Down presses navigate sections. Holding for more than 250 ms scrolls continuously until release. Left or Escape returns. |
| `S` | Open Diagnostics. Left, Right, or Escape returns to Mission Board. |
| `P` and `.` | Pause or resume the simulation clock. While paused, step forward 30 ms with `.`. |
| `R` | Reset the fixture or restart the automatic motion demo. |
| `D` | Switch between autoplay and manual inspection in the motion demo. |
| `T` | Cycle the current task through WORKING, DONE, WAITING, and ERROR without changing the page or selected task. |
| `M` | In List, update API, 5H, and 7D metrics and health state in sequence. |
| F1–F10 | Select empty, list, one-task, multi-task, done, working, loading, working-output, waiting, or error. |
| `I`, `U`, `V` | Select idle, unknown, or speaking, respectively. |

The `waiting` fixture moves to question two after confirming a regular
option on question one. The first option on question two returns to
question one. Confirming a regular option on question two moves the same
task to Working. The fixture responds to typed core intents by publishing
incremental snapshots. Production state does not depend on the fixture
or on animation completion callbacks.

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
sh tools/simulator/run_lvgl_simulator.sh --build-dir .build/lvgl-simulator --motion-demo
```

- The motion reference advances from the first Working row to the fourth,
  switches the same `task_id` to Done, opens Detail, and returns to List.
  It then captures steady focus A and A-to-B keyframes at 0, 55, 110, 165,
  and 220 ms in Waiting Detail. Check that the document track and scrollbar
  thumb stay in place. Keep only the reference frames needed for review.
- The Waiting capture records S2 forward and back at 0, 80, 140, 200, 270,
  and 340 ms. It records the Detail content exchange after S3 submission
  at 0, 302, 377, 452, 552, and 652 ms.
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
sh tools/simulator/run_lvgl_simulator.sh --scenario multi-task --lvgl-root /absolute/path/to/lvgl__lvgl
sh tools/simulator/run_lvgl_simulator.sh --capture-voice-beam-dir /tmp/recording-beam --lvgl-root /absolute/path/to/lvgl__lvgl
```

The preview uses the production recording runtime and shared
`widgets/voice_beam` with simulated volume. Pass `--reduced-motion` for the
static waveform used by the device configuration. Boot and OTA suspend
the overlay, which applies the latest recording state when it resumes.
Page changes and task ownership changes preserve the global feedback.
