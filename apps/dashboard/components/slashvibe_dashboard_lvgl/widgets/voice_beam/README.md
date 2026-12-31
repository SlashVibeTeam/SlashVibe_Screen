# The recording ball and the audio waveform

This is the rendering component shared by P4 and the SDL2 business simulator, derived from the verified `ca94886` ball alignment implementation.
`slashvibe_dashboard_lvgl_sources.cmake` provides a source code list for both ESP-IDF and the simulator.

## Trigger and group layer

`apps/dashboard/widgets/slashvibe_voice_aurora_runtime.c` retains the existing entry name and `CONFIG_SLASHVIBE_VOICE_AURORA_ENABLE`
Configure keys, and use this component internally; the recording service path will no longer create JieGuang. The independent JieGuang diagnostic function will still be retained.

- `voice_overlay` never starts recording until `RECORDING`/`LISTENING`. `LISTENING` is the acquisition activation phase of the host.
- The triggering basis is the recorded conversation, independent of `global_voice_activity` and volume. Repetitive states, sequence changes, and pauses during speaking are not repeated.
- The recording feedback covers the list, details, and diagnosis page. When switching pages or tasks, the same segment of the recording continues to play.
- `target_task_id` (including 0), list focus, detailed tasks, and snapshot serial number changes are not repeated; only starts when the collection phase enters the collection phase.
- Lifecycle, OTA, and other elements that are explicitly paused at a higher level will remain hidden; when the recording resumes, it will continue from the same progress.
- After the collection stops or enters the transcription/submission/error stage, fade out after 180 ms; the main text and task content remain intact.
- Reduced motion uses a static expanded waveform, skipping the falling and continuous flow phases.

The recording layer is cropped within the 63 px high shared top bar. The underlying 768×70 RGB565 waveform canvas is offset by 7 px upwards, aligning with the bottom of the top bar.
It is superimposed with transparent small ball containers, 32x32 A8 halo and 12x12 A8 core.
Small ball reuse boardend `sv_dashboard_lvgl_status_glow_create_centered()`, material and base scaling; through sharing
`set_center()` and `set_deformation()` implement fall, stretch, and squash effects. It's not a video or GIF.

The waveform is drawn in real time through an integer lookup table. The three groups of waves cycle horizontally, with the height of the waveform changing as the volume adjusts. The waves continue to flow even when the audio is muted.
The permanent Canvas occupies 112,000 bytes, and the waveform model includes 1 KiB for the color table. No objects are created or frame buffers are allocated per frame.
All objects and buffers are pre-constructed at the time of UI initialization. If the allocation fails, the initialization will return false. Components are released by the parent object.

## Call constraints

Only called in the LVGL UI thread. The runtime consumes a shared 33 ms frame slot, which is not drawn when hidden; only the latest frame is displayed if it is delayed.
The volume is input via `slashvibe_voice_aurora_runtime_set_audio_level(0..1)`; no real audio capture link was added this time.
No fake volume is generated within the component. The G key of the SDL composition provides an analog input. It is still necessary to measure the FPS, PSRAM/cache, and parallel load at the board level.

## Verification

- `voice_beam`: Board-side A8 small ball ready for pixels, 88 frozen wave frames, deformation/cutting/transparency and memory recovery.
- `voice_recording_runtime`: Recording edges, repeated snapshots, silent transitions, no repeat after page/task change, pause, end, and repeat under the real LVGL.
- `voice_recording_detail`: Keyframe capture start/end on the full business details page.
- `simulator_scenario`: Records the current details of the task, retaining the task data.

The verification is based on the repository `ESP32P4_LVGL_2Screen`, baseline `f5c7621`, and any uncommitted changes.
ESP-IDF 5.5.4 + `sdkconfig.defaults.real_v2_boe_3_97_no_small` Compilation passed; not burned, does not affect real-machine performance or V4 product acceptance.

This historical baseline registered 14 CTest cases. The current SDK provides the [host test entry points](../../../../../../tests/README.md).
`hostlink_dispatch_test.sh` Exit 1; the full business screenshot also exits before the first frame 1.
Both items are reproducible in the unmodified main/f5c7621, not marked as passed; the screenshots for the recording-specific suite and the native button process are both passed.

For measurements, results, and boundaries related to incremental rendering and P4/SDL scheduling alignment, refer to [performance.md](performance.md).

At the entrance of the list: covering empty list for global recording, task recording to return the list, changes in list focus/task attribution, continuous playback on the entire page, and stop and re-recording.
All ordinary/reduced-motion business captures include list scenarios; native windows have been verified to start and end with list spaces, as well as continuous playback across pages.
