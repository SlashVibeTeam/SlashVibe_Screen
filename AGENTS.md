# Screen repository agent instructions

This repository owns the ESP32-P4 Screen firmware, LVGL UI, HostLink/CDC,
Simulator, and device maintenance implementation, and documents the
Screen implementation, compatibility limits, and verification procedures.

## Before working

- Run `git status --short --branch`. Confirm the checkout, the owner of any
  dirty files, and how to recover them.
- Identify builds, tests, and evidence by repository, commit, clean or dirty
  source state, and hardware profile. A branch name is an alias.
- Preserve uncommitted changes from other tasks. A clean candidate requires all
  necessary files to be tracked.
- Use source and executable tests as the primary evidence for product
  behavior. Update README, DESIGN, and readiness records after acceptance of
  the corresponding checkpoint.

## Coding standards

- Use English for new or revised code identifiers, comments, and docstrings.
  Preserve existing API names and protocol identifiers when compatibility requires it.
- Write Git commit subjects and bodies in English.

### Function naming

- Use `snake_case` for C functions. For exported functions, put the owning
  module's established prefix first and the action or query last, as in
  `sv_ui_runtime_start` and `sv_system_boot_is_complete`.
- Name functions for what they do. Use a verb for an operation and a predicate
  for a boolean query. Reuse established terms and word order for the same
  concept across related functions.
- Match the Mac app's terminology for shared concepts. `host` means the Mac
  side, `screen` means the P4 unit, `display` means its display function, and
  `cdc` means the USB link between the Mac and Screen.
  See the [SlashVibe APP naming principles](https://github.com/SlashVibeTeam/SlashVibe_APP/blob/5b4a6e5f8390db182582394dbff59f34b2b713c4/docs/architecture/naming.md).

## Documentation

- Start with the root `README.md`. Use `docs/DESIGN.md` for Screen boundaries
  and `docs/README.md` to find operating and maintenance procedures.
- Use [C and C++ standards](docs/development/coding_standards.md) for new code.
- Keep component-level contracts alongside their implementation. Cite pinned
  upstream commits for fields, directions, and topology shared by Mac, P4, and AW.
  The companion Mac app repository is [SlashVibeTeam/SlashVibe_APP](https://github.com/SlashVibeTeam/SlashVibe_APP).
- Write new and substantially updated documentation in English. Preserve code
  symbols, commands, protocol fields, log output, and chip names as written.
- Use Git history to investigate retired board profiles and removed approaches.
  Identify the board, source revision, and scope in retained V6 evidence.
- Clean up task-generated `.omx/`, build directories, bulk screenshots, object
  files, and caches when the task ends. Keep these outside documentation and
  release artifacts.

## Script entry points

- Place user tools in `tools/`. Use the local `creator_tools/` directory for
  maintainer tools when available, with macOS launchers in `creator_tools/launchers/`. The quick pairing
  launcher calls `creator_tools/device/pair_tx_led.py`. The batch flashing
  launcher calls `creator_tools/firmware/flash_batch_package.sh`.
- Preserve execute permissions when moving a `.command` launcher. Verify path
  resolution and argument forwarding from outside the repository using a
  simulated interpreter or `--help`.

## Implementation boundaries

- One UI task owns LVGL writes. USB RX, audio, OTA, MicControl, and background
  workers publish state through the UI owner.
- USB CDC/HostLink uses one reader and one serialized writer. Route operations
  through the Mac app while it owns CDC. Independent senders, capture tools,
  and serial clients require exclusive ownership when the app releases it.
- Bound queues, waits, and watchdogs for actions, snapshots, audio, and
  maintenance. Surface failures explicitly.
- Use the existing app-owned transport for Screen application OTA. Verify the
  version, running and configured partitions, and
  `OTA_HEALTH state=valid pending_verify=0` to confirm success after any END
  ACK, `SVOTA:DONE`, and USB re-enumeration.
- When the result is uncertain, retain the activation journal and stop new
  installations. Reconcile state before considering any further action on END.
- Use standard ESP-IDF ROM flashing for a blank V6 board, partition migration,
  and recovery when both application slots fail. Preserve NVS during standard
  flashing. The normal application provides Dashboard and maintenance.

## Builds and evidence

- Build V7 by default in `.build/idf-v5.5.4-real-v7`. Select `--board v6`
  for V6 in `.build/idf-v5.5.4-real-v6`. Keep each board's configuration
  and verification evidence separate. V1, V2, V4, and Waveshare profiles were retired on
  2026-10-20. Reproduce them in an explicit historical checkout. Verify the
  target device and partition identity before flashing.
- Use exactly ESP-IDF `v5.5.4` for official Screen builds, tests, and release
  evidence. Record results from other versions as diagnostic or compatibility
  evidence.
- Reuse the canonical directory for the profile. Historical board build
  directories belong in historical checkouts. Use a managed temporary
  directory for an isolated build and remove it at the end of the task.
- `E1-software` covers static review, host tests, Simulator, and clean builds.
  `E2-v2-compat` covers shared V2 behavior. Qualify V6 on actual V6 hardware
  using the same clean candidate. Historical `E3-v4-product` evidence applies
  to V4.
- Require V6 hardware evidence from a clean candidate for DSI, optics, AW
  UART/I2S, physical input, TX USB, ROM reinstallation, OTA rollback, and stability.

## Stop conditions

- Stop builds, moves, and cleanup if the dirty-file owner, target commit,
  hardware profile, or partition identity is unknown.
- Stop wire promotion when the upstream protocol is unresolved or two official
  topologies coexist. Record the implementation differences.
- Stop version and qualification binding if documentation describes an
  unaccepted implementation, release-critical files are untracked, or a
  clean checkout cannot reproduce the result.
- Mark relevant hardware checks `BLOCKED_V6` when a V6 board or required
  connection is unavailable. Continue software checks and any explicitly
  requested historical compatibility work that can proceed.
