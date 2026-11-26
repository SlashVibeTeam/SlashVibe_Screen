# Verify incremental rendering of audio waveform

Baseline: Repository `ESP32P4_LVGL_2Screen`, `f5c7621` plus a round of recorded ball replacements (no amendments submitted at the beginning of this session).
Optimization is also part of the software verification process, but it is not tied to submission or real-machine qualification. Date: 2026-09-10.

## Measurements taken simultaneously

Apple arm64, LVGL 9.4.0, CMake release; executable files are optimized for alternating runs in 5 rounds, with 900 frames per round for each scenario.
Measure the median CPU time of `voice_beam_tick` + LVGL software synthesis + mock flush; includes the overhead of scene-based rewind.
Only include SDL window submission, P4 bus transfer, PSRAM/cache, screen rotation, audio, or USB competition.

| scene | Optimized ms/frame | Optimized: ms/frame | Acceleration ratio |
| --- | ---: | ---: | ---: |
| Small ball phase only | 0.1138 | 0.0103 | 11.05× |
| The full start animation | 0.1154 | 0.0406 | 2.84× |
| Silence the flow. | 0.0202 | 0.0134 | 1.51× |
| Full-scale flow | 0.0283 | 0.0285 | 0.99× |

The calculation time for the full-scale waveform is roughly the same; the gains are mainly in the small ball stage, expansion stage, and silent flow. These Mac numbers should not be considered as the FPS at the board end.

The number of pixels flushed per frame in LVGL flush within the same benchmark: approximately 56,000 → 1,199 for the small ball, average for the starting animation
15,438 → 56,000, Silence 15,438 → 8,800, Average of full scale 15,438 → 53,580.
This is the LVGL dirty area synthesis range, which is not equal to the actual amount of data sent by the physical display bus.

## Optimization methods and their costs

- The waveform model provides a conservative range of visible lines; only the union of the frames before and after are redrawn, and the old pixels are cleared when the wave peaks fall.
- Color changes require a full redraw; the initial stage without waveforms is only updated by LVGL for the ball image area.
- Canvas uses local cache flushing with `lv_obj_invalidate_area`; it no longer refreshes the entire 800×70 image per frame.
- The boundaries are derived from the two maximum values in the existing LUT. 112,000 bytes of RGB565 Canvas space and the original 1 KiB color table are preserved.
  No additional animation frame buffers, large LUTs, or temporary stacks of KiB were added. The widget has one more line number, and the runtime has one more frame sequence number.

## Both ends behave differently.

For shared runtimes, frames are divided into slots of 33 ms based on the start time of the recording. Previously, it was described as "current callback interval >= 33 ms from the last one".
The 15 ms UI tick is not rendered until every 45 ms; now the callback only takes the latest frame slot, without retrying rendering of multiple frames.

In the steady-state interval of 1,980 ms for the analog clock: the 5 ms callback changed from frame 57 to frame 60, and the 15 ms callback changed from frame 44 to frame 60.
The latter refers to the increase in frame rate from approximately 22.2 FPS to approximately 30.3 FPS; the actual performance in real machines still depends on the time required for a complete frame to be processed.
The complete RGB565 synthesis video of 25 common time points is consistent in frame hashing at both callback frequencies, covering the same volume trajectory,
Repetitive states, paused and resumed states, stop and replay. The latest state is only drawn once when there is a pause.

The simulator also hides the recording layer with the priority of P4 / OTA, and provides the `--reduced-motion` multiplexing board static mode.
The real audio reception is not covered by this modification; the analog volume is still only injected by SDL composition.

## Regression protection

- The original plate-side small ball material/stellation standby pixel alignment with 88 frozen wave frames.
- Added a comparison of 1,800 frames between "incremental rendering" and "full rendering", covering full-scale falloff, restarting playback, and background color change.
- Add an equalization check for 25 complete composite images under 5 ms/15 ms scheduling.
- CTest includes two types of start/end capture: the normal business details page and the reduced-motion version.

Reproducibility performance measurement:

The following commands are only applicable to the historical checkouts of the benchmark target (e.g., `71f6b584`).

```sh
cmake -S simulator -B /tmp/beam-bench -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSLASHVIBE_LVGL_SOURCE_ROOT=/absolute/path/to/lvgl__lvgl
cmake --build /tmp/beam-bench --target slashvibe_voice_beam_benchmark
/tmp/beam-bench/slashvibe_voice_beam_benchmark
```

All 14 CTest items passed under the Debug configuration; the compilation of ESP-IDF 5.5.4 according to the V2 board-level defaults was successful.
The native window checked for local refresh during the start, full volume, and fall-off, with no afterimages. The real device frame rate has not been recorded or measured yet.
