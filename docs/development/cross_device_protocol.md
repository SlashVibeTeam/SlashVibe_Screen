# Screen V6 and V7 cross-device protocol

This reference covers the normal Screen application in firmware `0.3.205` with ESP-IDF `v5.5.4`. Use the capabilities advertised by the current device connection. [Development index](../README.md)

## Transport topology

The SDK defaults to [V7](../hardware/screen_v7.md) (`real_v7_boe_3_97_no_small`). V6 (`real_v6_boe_3_97_no_small`) uses the same outer framing. Check the `board` field in `sys.protocol.hello` and the profile at offset 44 of the extended `0x85` capabilities response. Both profiles have the same partition digest. A V6 update must reject a different device profile, an image manifest for another board or a P4 v3.x image. Verify Mac identification, TX USB and RX UART/I²S on a V7 board.

| Link | Transport | Traffic |
| --- | --- | --- |
| Mac ↔ P4 | High-speed USB CDC, Pigweed HDLC | HostLink tasks and input, CTL1, diagnostics, OTA and maintenance |
| Mac → P4 | USB Vendor Bulk OUT | Full-screen Baseline JPEG |
| Mac ↔ P4 | USB UAC2 | RX microphone PCM to the Mac and speaker PCM to Screen |
| P4 ↔ RX | UART | Input, power, LED, wired pairing and RX OTA. V6 adds Hall sensing, V7 adds six-axis IMU and haptics |
| RX → P4 | I²S | Microphone PCM |
| P4 ↔ TX | POGO full-speed USB host, TX CDC | Maintenance handshake, channel 1 control exchange, TX OTA, pairing, logs and V6 shipping mode |
| TX ↔ RX | Internal 2.4 GHz radio | Controller input, wireless audio and bidirectional control |

Match CDC, Vendor, and CoreAudio endpoints by physical USB topology. CDC has one reader and one serialized writer. Tools acquire the port only after the app releases it. Workers hand bounded messages or snapshots to the sole LVGL UI task.

## USB CDC and HDLC

The normal Screen application defaults to `303A:40A2` and `SlashVibe V1`. If no serial override is configured, USB uses the factory eFuse MAC as 12 uppercase hexadecimal digits.

Multibyte values are little-endian. UTF-8 lengths count bytes. Offsets below start at the first decoded payload byte. HDLC uses control byte `03` and flag `7E`. Escape `7E` and `7D` as `7D` followed by the original byte XOR `20`. The FCS is reflected CRC-32 over the unescaped address, control and payload. Append it little-endian before escaping. The payload limit is 2304 bytes. A short address encodes as `(address << 1) | 1`.

| Address | Wire byte | Payload |
| --- | --- | --- |
| 1 | `03` | Device messages, starting with a type byte |
| 2 | `05` | CTL1 JSON |
| 3 | `07` | Reserved. Real-time PCM runs over UAC2 |
| 4 | `09` | One UTF-8 debug command or result per frame. Commands omit CR, LF and NUL |
| 5 | `0B` | Maintenance operations correlated with a nonzero request sequence |

CDC may split or join frames at any byte. DTR close and re-enumeration invalidate partial frames and outstanding replies. Suspend and resume within a valid binding keep the session. Idle links may remain silent. Address, direction and type jointly identify a message. [HDLC](../../components/sv_usb_hdlc/sv_usb_hdlc.cc) · [CDC dispatcher](../../components/sv_hostlink/src/transport/usb_cdc_dispatcher.c)

## Address 1 device messages

The business session opens independently of CTL1. Mac sends a nonzero session ID with `0x01`. Screen echoes the ID in `0x02` with its role and task capacity. Repeating the same ID resends the identity. A new connection creates a new session, reads a fresh input baseline and sends a full snapshot.

| Type | Direction | Fields after the type |
| --- | --- | --- |
| `01` / `02` | Mac → P4 / P4 → Mac | ID u64. Reply adds role u8 (1 for Screen) and task capacity u8 |
| `18` | Mac → P4 | Snapshot ID u64, fragment index and count u16, total size u32 and data. Index starts at 0. Nonfinal fragments are 256 B. Total at most 256 KiB |
| `7E` / `7F` | P4 → Mac | ACK has snapshot ID u64, committed revision u32, digest u32 and duplicate u8. Reject has ID u64 and reason u8 (1 baseline, 2 invalid payload, 3 capacity, 4 digest) |
| `19` | P4 → Mac | Flags u8, physical state u8, new press and target bits u8, scroll direction u8, sample time u32 and optional targets |
| `1A` | P4 → Mac | Visible page u8, task ID and snapshot ID u64. Detail is page 1. Other pages send zero IDs |
| `1D` | P4 → Mac | Action u8, nonzero operation ID u32, task ID u64, snapshot ID u64 and action-specific data |
| `28` | Mac → P4 | Original action u8, operation ID u32, task ID u64, result u8 (0 failure, 1 opened, 2 stale Other dictation turn) |
| `29` | Mac → P4 | Task, question and Other-option IDs u64, candidate ID u32, status u8. 2 confirms opening and 0 reports failure without text. After 1, include 1–1024 B of UTF-8 |
| `2A` | Mac → P4 | Version u8 (1), stage u8 (1 start, 2 stop), nonzero dictation turn u32 |
| `2B` | Mac → P4 | Version u8 (1), platform u8 (1 macOS, 2 Windows), two reserved zero bytes. See [Host platform](#host-platform) |
| `33` | Mac → P4 | Version u8 (1), state u8 (0 off, 1 on), two reserved zero bytes. Send absolute state after binding and then on change |
| `2C` | Mac → P4 | Plugin catalog. See [Plugin switcher](#plugin-switcher) |
| `2D` | Mac → P4 | Plugin thumbnail fragment. See [Plugin switcher](#plugin-switcher) |
| `2E` | P4 → Mac | Plugin switcher event. See [Plugin switcher](#plugin-switcher) |

For input reports, the low flag bits encode change (0), baseline (1) or invalidation (2). Bit 2 marks a known page and bit 3 an Other candidate. The physical byte carries KEY1–KEY4 in its low four bits and joystick center, left, right, up or down (0–4) in bits 4–6. The press byte has newly pressed keys in the low nibble and targeted keys in the high nibble. Scroll is 0 for none, 1 for up and 2 for down. The fixed payload is 9 B. Append the key target and then a separate scroll target as needed, each with task and snapshot IDs u64. For Other, append question and option IDs u64 and a nonzero candidate ID u32. Baselines and invalidations produce no new presses. Set reserved bits to zero.

### Host platform

`2B` host-platform-v1 tells Screen which operating system the bound host runs, so Screen copy can name it. The payload is exactly 5 B including the type. "Mac" in the address-1 tables means the bound host, Windows included.

| Offset | Field | Value |
| --- | --- | --- |
| 0 | Type u8 | `2B` |
| 1 | Version u8 | 1 |
| 2 | Platform u8 | 1 macOS, 2 Windows. Other values are reserved |
| 3 | Reserved u16 | 0 |

Example for Windows: `2B 01 02 00 00`.

- Send it once after Screen replies `02` to the current `01` bind, and again after every new bind. The value is absolute and idempotent; repeat it freely. Screen ignores it before binding.
- Screen keeps the platform for the bound session only. A new connection, session reset or disconnect returns to the default.
- Screen ignores frames with a different size or version, nonzero reserved bytes or a reserved platform value. There is no ACK.
- Without a valid `2B`, Screen names the Mac. This keeps older hosts unchanged.
- Screen uses it for the Waiting hints `Right to open on …`, `Completing on …` and `Check on …` and the `Open on …` title. Text sent by the host is not rewritten; the host sends its own platform wording.

**Compatibility.** Firmware without this message drops unknown address-1 types in `slashvibe_hostlink_device_frame` without a reply, so the host can send `2B` unconditionally. Do not append the platform to `01`; older firmware accepts only a 9 B bind. [HostLink receiver](../../components/sv_hostlink/src/session/slashvibe_hostlink.c)

### Plugin switcher

With plugin-switcher-v1, KEY4 opens a row of cards on the current page, opens a five-column, three-row overview on the next press and closes it on the third. KEY3 closes either view. The joystick uses the Dashboard orientation setting. KEY2 confirms the focused card in either view, including during a recording. Agent Monitor is always first. The host lists the enabled plugins and manages their processes, frames and streams.

Screen and compatible Mac hosts implement this exchange. Check the catalog handshake on each binding. [Earlier Mac hosts](https://github.com/SlashVibeTeam/SlashVibe_APP/blob/dc57f708021a5166b78aff04ca5adcf9c5d34567/Sources/SlashVibeDeviceProtocols/DevicePlugins/DeviceInputDispatch.swift) handle source rotation themselves. See the [Screen codec](../../components/sv_hostlink/src/session/plugin_switcher_frame.c) and [protocol tests](../../tests/host/plugin_switcher/).

**`2C` plugin catalog (Mac → P4).** One frame, at most 1310 B.

| Offset | Field | Value |
| --- | --- | --- |
| 0 | Type u8 | `2C` |
| 1 | Version u8 | 1 |
| 2 | Revision u32 | Nonzero. Change it whenever an entry, the order or `shown` changes |
| 6 | Shown u32 | Source on screen now: 0 for Agent Monitor, otherwise a listed plugin ID |
| 10 | Clock u16 | Host local time as minutes since midnight (0–1439), `FFFF` when unknown |
| 12 | Count u8 | Plugins that follow, 0–24. Agent Monitor is not listed |
| 13 | Reserved u8 | 0 |
| 14 | Entries | Per plugin: ID u32 (nonzero, unique, stable for the session), flags u8 (bit 0 `cannot_start`, other bits zero), name length u8 (1–48) and UTF-8 name |

- Send it after Screen replies `02` to each new bind, whenever the enabled plugins, their order, `cannot_start` or `shown` change, and after each `2E` opened event so the clock is fresh. List the plugins in the order to show; the default is by display name. Repeating an identical catalog is harmless.
- Screen keeps the catalog for the bound session only and drops it on a new bind, a session reset or a disconnect. Screen ignores the whole frame for another version, a zero revision, a clock outside 0–1439 other than `FFFF`, a nonzero reserved byte, more than 24 entries, a zero or duplicate ID, reserved flag bits, a name length outside 1–48, invalid UTF-8, trailing bytes, or a `shown` that is neither 0 nor listed.
- HostLink queues `2E` event 0 on acceptance, including while a plugin streams. Revisions, IDs and thumbnail serials are scoped to this binding. A new binding invalidates cached names and pictures even when the new host reuses those values.
- Plugin labels, name cards and the failure page support Latin text and Chinese characters covered by the [CJK font assets](../../assets/ui_pack/). Send the UTF-8 display name and truncate only at a character boundary within 48 bytes. Hosts that substitute an ASCII plugin ID for a non-ASCII name will display that ID.
- Example, revision 3, plugin 7 shown at 14:30, `Focus timer` (7) and `Lyrics` (9, cannot start): `2C 01 03 00 00 00 07 00 00 00 66 03 02 00`, then `07 00 00 00 00 0B` and the 11 name bytes, then `09 00 00 00 01 06` and the 6 name bytes.

**`2D` plugin thumbnail (Mac → P4).** A thumbnail is 224 × 224 RGB565 little-endian pixels, row-major, 100352 B. It is the plugin's latest frame: the left 480 × 480 square of the 800 × 480 logical frame (x 0–479, full height), scaled to 224 × 224. Screen shows the whole thumbnail scaled to the card, 220 px in the row and 108 px in the overview, without further cropping. Send it in 49 fragments of exactly 2048 B.

| Offset | Field | Value |
| --- | --- | --- |
| 0 | Type u8 | `2D` |
| 1 | Version u8 | 1 |
| 2 | Plugin ID u32 | A plugin in the current catalog |
| 6 | Serial u32 | Nonzero. Change it for each new image of this plugin |
| 10 | Index u16 | 0–48, in order |
| 12 | Count u16 | 49 |
| 14 | Data | 2048 B of pixels |

- Screen assembles one thumbnail at a time. Index 0 starts a new image and abandons any partial one. A gap, a different plugin or serial, an unknown ID, a wrong count or a wrong data length abandons the partial image. The image becomes visible after index 48. There is no ACK.
- Send thumbnails for every plugin with a frame after the catalog, and again after each `2E` opened event. While the switcher is open, refresh a changed plugin at most twice per second. Until a plugin has a thumbnail, its card shows its name.

**`2E` plugin switcher event (P4 → Mac).** Each event is 11 B and requires no ACK.

| Offset | Field | Value |
| --- | --- | --- |
| 0 | Type u8 | `2E` |
| 1 | Version u8 | 1 |
| 2 | Event u8 | 0 catalog accepted, 1 opened, 2 closed, 3 selected |
| 3 | Revision u32 | Catalog revision Screen used |
| 7 | ID u32 | 0 for Agent Monitor or a plugin ID, as below |

| Event | ID | What Screen did | What the Mac does |
| --- | --- | --- | --- |
| 0 catalog accepted | 0 | Stored the catalog | From now on in this session, KEY4 in `0x19` no longer rotates sources |
| 1 opened | Page shown before KEY4 | If it was streaming, Screen left streaming as a display exit (`display.mode.read` then reports `agent_monitor`) and now shows the switcher | Stop sending Vendor JPEG and treat the display mode as `agent_monitor`. Ignore KEY1–KEY3 and the joystick in `0x19` until event 2, event 3, confirmed entry into streaming or a new binding. Suppress both host mappings and plugin input. Send `2C` and fresh thumbnails |
| 2 closed (KEY3, or KEY4 in the overview) | Page to return to | Closed the switcher. For Agent Monitor it shows the page that was open. For a plugin it keeps the switcher on screen until streaming resumes | For a plugin, set `display.mode.set` `streaming` and send a full frame within 1 s. For 0, nothing |
| 3 selected (KEY2) | Chosen card | Agent Monitor: shows the session list. A startable plugin: waits for streaming as above. A plugin with `cannot_start`: shows its name and `Can’t start` | For a startable plugin, select it, set `streaming`, send a full frame within 1 s and update `shown`. Leave a `cannot_start` page on Screen. For 0, set `agent_monitor`, stop the plugin stream and set `shown` to 0 |

- Screen holds a startable plugin selection or return for up to 1500 ms. KEY4 during that wait reopens on the pending plugin. If the stream does not start, Screen shows Agent Monitor.
- A stream taking the panel dismisses an open switcher without sending event 2 or 3. On confirmed entry into `streaming`, clear the open flag and reset input tracking, even if the mode request crossed an opened event.
- Suspend preserves the catalog and queued events for the same binding. HostLink defers writes until resume and retries a failed event on a later worker pass. Hosts must tolerate duplicate events. Screen discards pending events on rebind and cancels unsent opens on stream takeover.
- The worker sends the triggering physical report (`0x19`) before reporting a close or selection. The four-entry queue can coalesce older confirmations or switcher states under sustained backpressure. The host should reset its input baseline on open, close and selection.
- When the selected or shown plugin leaves the catalog, Screen returns to Agent Monitor.
- Example, plugin 7 selected under catalog revision 3: `2E 01 03 03 00 00 00 07 00 00 00`.

**Compatibility.** Firmware without plugin-switcher-v1 drops `2C` and `2D` and never sends `2E`. Keep KEY4 rotation until event 0 arrives for the current session. Without a catalog, Screen keeps the earlier KEY4 behavior: it ends a Mac session with Return and otherwise does nothing locally.

### Interaction actions and results

Screen sends each `0x1D` action once. Its common header is 22 B including the type. The Mac deduplicates by action, operation ID and task within the connection, then checks the current question and allowed actions. Sizes below include the header.

| Action | Additional fields | Behavior | Size |
| --- | --- | --- | --- |
| 1 Submit | Question ID u64, selection bitmap u8, dictation turn u32 if Other is selected | Save an answer, submit a group or make an approval decision. Bits 0–5 follow the supplied answer order. Set at least one bit. | 31 or 35 B |
| 2 Open | Current question ID u64 when opened from Waiting | Open the original session on the Mac. The Mac takes joystick control after a matching `0x28` result 1. | 22 or 30 B |
| 3 Return | None | Reuse the Open operation ID and task. Screen immediately regains joystick control. Moving left from a Waiting session returns to the current question. | 22 B |
| 4 Previous | Current question ID u64 | Return to the preceding question from the local Back row. | 30 B |
| 5 Skip | Current question ID u64 | Leave the question unanswered when field 9 permits skipping. | 30 B |

Snapshots confirm progress for actions 1, 4 and 5. The Mac sends `0x28` result 0 for rejection or a failed write-back and result 2 for a stale Other dictation turn. Screen matches the connection, action, operation ID and task. It preserves the draft on failure and reports an unconfirmed outcome when delivery is uncertain or no progress arrives within eight seconds. Check the Mac for the actual outcome before repeating a decision.

Open and submission have independent deadlines. After an uncertain Open write or an eight-second timeout, Screen sends Return with the original operation ID. Screen ignores late results for cancelled operations and late takeover replies after a failed or closed Open. [Interaction queue](../../components/sv_hostlink/src/session/interaction_queue.c)

### Other dictation

Pressing KEY1 on Other adds the task, question, option and candidate IDs to the input report. The Mac sends `0x29` status 2 only for a new recording, status 1 with final text, or status 0 on failure. A failed start can report status 0 directly for a pending candidate. A failed replacement preserves the last valid draft. When a short press locks recording, pressing KEY1 again stops the original turn and keeps its result binding.

Moving focus preserves a bound Other selection. Changing questions, deselecting Other or starting a new connection invalidates the old binding. Discard stale results without filling the answer or triggering a generic paste.

Send dictation start after opening the current Screen microphone. Send a matching stop on completion or cancellation. Start turns strictly increase within the session. Stale or duplicate edges are ignored. Reconnection clears the active turn. There is no application ACK.

### Task snapshots

The transaction has version u8 (6), mode u8 (0 full, 1 delta), snapshot ID u64, base and target revisions u32, state digest u32, a sequence of operations and CRC32 u32 over all preceding bytes. The full snapshot uses base revision zero. Each operation starts with type u8 and body length u32.

| Operation | Body |
| --- | --- |
| 1 add, 2 update | Task ID u64, task revision u32, then TLVs in ascending field order with no duplicates. Each TLV is field u8, length u16 and data |
| 3 delete | Task ID u64 |
| 4 order, 5 select | Ordered u64 IDs for all final tasks, or a single selected u64 ID (0 clears selection) |
| 6 Token metrics, 7 board metadata | Metrics have flags u16, row count u8 and selected index u8 (`FF` for none), then version and inclusive length u8 for each row. Zero rows clears the metrics. Board metadata has flags and hidden-task count u16, both zero to clear |

Fields 1–3 are provider u8, state u8 and elapsed seconds u32. Fields 4–7 are title, progress, prompt and reply. Add requires fields 2–7. State values 0–6 are Idle, Run, Check, Input, Approve, Error and Unknown.

The provider field has exactly one byte. IDs 0–5 are unspecified, Claude Code, Codex CLI, Gemini CLI, Cursor and Codex App. IDs 2 and 5 share the Codex icon, and IDs 4 and 28 share the Cursor icon. The remaining values follow this table.

| IDs | Providers in order |
| --- | --- |
| 6–12 | Antigravity, Claude, Cline, CodeBuddy, Devin, DSH, GitHub Copilot |
| 13–19 | Grok Bot, Hermes Agent, Junie, Kilo Code, Kimi Code, Kiro, OpenClaw |
| 20–27 | OpenCode, OpenHands, Pi Agent, Qoder, Qwen Code, Roo Code, Trae, Windsurf |
| 28 | Grok Build |

Unknown IDs remain in the digest and leave the icon area empty. Omission on add is canonically `01 01 00 00`. Omission on update retains the provider. Explicit 0 clears it. Grok Bot encodes as `01 01 00 0D`, Grok Build as `01 01 00 1C`, and unmapped ID 29 as `01 01 00 1D`. These IDs apply to V6 task field 1. The Token metrics enum stays independent. Older firmware requires field 1 on add and validates its older ID range. Confirm receiver support before using extensions.

The state digest is CRC32 over canonical add operations in ascending task ID order, followed by order, selection and present metrics or board metadata. Apply the reassembled transaction atomically. Reuse the commit ACK for duplicate transactions and send a full snapshot again after a baseline reject. [Task decoding](../../components/sv_hostlink_tasks/src/task_state_v6.c) · [Snapshot channel](../../components/sv_hostlink/src/messages/snapshot/channel.c)

### Waiting questions and controls

**Field 8** replaces the entire Waiting question. Zero length clears it. The body contains question ID u64, question type and `right_action` u8, prompt length u16, prompt, option count u8 and, for each option, ID u64, attributes u8, text length u16 and text. Types 1–4 are single choice, multiple choice, text and open on Mac. The low seven bits of `right_action` encode next (1), submit group (2), submit question (3) or open on Mac (4). Bit 7 permits going back. Option bit 0 marks Other, at most once. Choice questions have 1–6 options. Other types have zero. The prompt limit is 320 B and each option is limited to 128 B. A draft appends a selection bitmap u8 and dictation turn u32. A selected Other has a nonzero turn and UTF-8 text. Otherwise the turn is zero.

**Field 9** must immediately follow field 8 in the same task operation. A nonempty field 9 requires a question in field 8 and exactly six data bytes.

| Offset | Field | Value |
| --- | --- | --- |
| 0 | Version u8 | 1 |
| 1 | Flags u8 | Bit 0 `can_skip`, bit 1 `can_open`, bit 2 `completing_on_mac`. Set all other bits to zero. |
| 2 | Index u16 | One-based question index, at most the total |
| 4 | Total u16 | Number of questions in the request, at least 1 |

When either field changes, send both in the delta. To clear an extended question, send `08 00 00 09 00 00`. To remove only its controls, send the complete question followed by a zero-length field 9. A replacement field 8 with absent or empty controls resets the local total to zero. Include a nonempty field 9 after field 8 in the canonical add length and CRC32. Omit empty or absent controls from the digest. Screen rejects the entire transaction for a standalone field 9, invalid length or version, reserved flags or an out-of-range index. Assign a new question ID if the meaning, option IDs, order or Other attribute changes.

**Key routing.** The V6 Dashboard reads the controls from each question. The CTL1 handshake and TX/RX input formats stay the same.

- Screen owns the option focus and does not report it. A question opens with its first option focused once that row is fully visible, and ignores KEY2 for the next 300 ms. An approval needs a move down first.
- KEY2 confirms a single choice or a supported approval. For multiple choice it toggles answers and submits on Done. Other requires valid text and a finished dictation turn. Done and Back occupy no answer bits.
- KEY3 sends Skip only when `can_skip` is set. If answers are missing at the end of a request, the Mac opens the completion view with confirmed answers filled in and sets `completing_on_mac`. Screen pauses local answering while the Mac completes the request.
- Moving right with `can_open` set opens the original Mac session without sending the local draft. Without a plugin catalog, KEY4 switches display sources on the Mac. With one, KEY4 opens the Screen's [plugin switcher](#plugin-switcher). While the Mac holds joystick control after Open, KEY4 also ends that control: Screen sends Return (action 3) and still reports KEY4 in `0x19`, so the Mac sees both.
- For a local Waiting question with field 9, `0x19` retains the full physical state and marks new KEY2 and KEY3 presses with target bits `0x20` and `0x40`. Both share a single task target. Marking continues during Mac completion. Recording, remote control and streaming use their own input routes. Only KEY1 can carry an Other candidate.
- The Mac consumes targeted KEY2 and KEY3 presses and their releases before applying generic shortcuts. It acts on `0x1D` for the decision. This prevents a local answer from also triggering Return, stop or undo.

**Compatibility.** Older firmware that recognizes only fields 1–8 rejects transactions containing field 9. A host using field 8 alone can still accept answers via KEY2 or Done. Choice questions then disable skipping and opening on the Mac. Text and host-entry questions still open with `right_action=4`. Older Mac versions may also trigger generic shortcuts because they lack the new key routing. Use matching versions to verify physical controls, completion and dictation on V6 hardware.

## Address 2 CTL1

One UTF-8 JSON object per frame, at most 1024 bytes. Once DTR is asserted, the first request is:

```json
{"id":1,"target":"ESP32P4","method":"sys.protocol.hello","args":{}}
```

Increment nonzero IDs across targets and methods within the connection. Replies echo `id`, `target`, and `method`, with `ok` or `error`. Events carry `id=0` and `seq`. Frame-level rejects use `sys.frame.reject`. Reusing an ID with the same request returns its cached terminal result. Changed arguments return `id_reused`, and IDs older than the cache return `expired_id`. Retry a read with a fresh ID after an explicitly retryable result. Read actual state first when the outcome of a write is unknown.

| Method | Arguments and result |
| --- | --- |
| `ESP32P4/sys.protocol.hello` | Empty object. Check `mode`, `board`, `fw` and connection limits. Normal firmware reports `application` |
| `ESP32P4/sys.protocol.list` | Empty or `cursor`. Up to eight entries per page, with `next_cursor` |
| `display.mode.read` / `display.mode.set` | Read with an empty object, write `mode` as `agent_monitor` or `streaming`. Success returns `ok.mode` |
| `settings.screen.read` / `settings.screen.apply` | Read returns `revision`, `values`, and `persistence`. Apply takes `expected_revision` and nonempty `changes` |
| `diag.firmware.read` | Version, ESP-IDF and ELF SHA-256 |
| `maint.ota.inspect` | `app`, `version`, `running`, `configured`, `health`, `pending_verify`, `recovered`, `last_invalid` |
| `TX/status.battery.read` / `status.hall.read` | Battery or V6 Hall status from the RX link. Battery updates can arrive as `status.battery.changed` |
| `TX/status.dock.read` | Empty object. Whether the controller sits on the dock, see below. Changes arrive as `status.dock.changed` |
| `TX/usb.control.capabilities` | Read the channel 1 formats, size limits, timeouts and current TX handshake status from Screen. |
| `TX/usb.control.exchange` | Send one channel 1 control request to a docked TX and receive its matching reply. [Frame formats](#docked-tx-usb-control-exchange) |

The firmware bounds display mode changes at 1500 ms and settings writes at 3000 ms. [Registered queries](../../components/sv_hostlink/src/control/runtime/ctl1_queries.c)

### Docked TX USB control exchange

Use the existing Screen CDC connection. After `sys.protocol.hello` on address 2, look up `TX/usb.control.capabilities` and `TX/usb.control.exchange` in `sys.protocol.list`. Screen advertises both methods when TX USB maintenance, AC710 USB compatibility and GPIO26/27 wiring confirmation are enabled. Wireless AUX, Hall sensing and shipping mode have separate capability flags. Neither method takes a board argument. Check `board` for device identification and OTA. [BSP capabilities](../../components/bsp/Kconfig) · [TX handlers](../../components/sv_hostlink/src/control/runtime/ctl1_tx_commands.c)

#### Discover capabilities and connect

Send an empty argument object to read the bridge limits and handshake status. This query neither starts the USB host nor sends a command to TX. Use a new CTL1 ID for each refresh. Each example below shows a request followed by its reply.

```jsonl
{"id":10,"target":"TX","method":"usb.control.capabilities","args":{}}
{"id":10,"target":"TX","method":"usb.control.capabilities","ok":{"version":2,"channel":1,"max_request_bytes":32,"max_reply_bytes":32,"max_wire_request_bytes":32,"max_wire_reply_bytes":44,"min_timeout_ms":100,"default_timeout_ms":1000,"max_timeout_ms":3000,"variable_length":true,"connected":true}}
```

- Bridge version 2 supports variable-length payloads. The inner TX USB frame remains version 1. `connected=true` means the current maintenance handshake has completed. TX firmware determines which commands it supports.
- Dock TX and issue `SVDBG:TXUSB STATUS` on address 4 to start the USB host. Wait for `state=READY usb_now=1 protocol=1`. The first valid exchange can also start the host and return `unavailable` while the handshake completes.
- If an older Screen lists only `exchange`, use fixed 4 B requests and replies. Older controllers may respond only to PING. Probe read-only commands first. A timeout leaves command support and execution uncertain.

#### Request and reply formats

Prefer `hex` for payloads. Screen assigns the TX USB sequence and handles framing. This device information query sends 4 B and receives 15 B on V7 TX firmware `1.1.0.131`. [Example exchanges](../../components/sv_hostlink/tests/v7_ctl1_test.c)

```jsonl
{"id":11,"target":"TX","method":"usb.control.exchange","args":{"hex":"18010000","timeout_ms":1000}}
{"id":11,"target":"TX","method":"usb.control.exchange","ok":{"hex":"190141433731305458008300010107"}}
```

Use `wire_hex` for complete frames. Screen checks COBS encoding, version 1, channel 1, a nonzero sequence, the declared length and CRC32C. It preserves the request sequence and returns the actual TX reply sequence. Here PING uses sequence 4 and PONG uses sequence 3.

```jsonl
{"id":12,"target":"TX","method":"usb.control.exchange","args":{"wire_hex":"040101040204091e2aa55a52ade5e100"}}
{"id":12,"target":"TX","method":"usb.control.exchange","ok":{"wire_hex":"040101030204091f2aa55aee02f9c600"}}
```

| Choose one format | Host to Screen | Screen to host |
| --- | --- | --- |
| `hex` | 1–32 B channel 1 payload | 1–32 B reply payload |
| `wire_hex` | One 13–32 B frame with a 1–20 B payload | One 13–44 B frame with a 1–32 B payload |

Use two hexadecimal digits per byte, in either case, without spaces or a `0x` prefix. Each CTL1 request string is limited to 64 characters. Framing adds 12 B at these sizes, including a single trailing `00` delimiter. Screen returns exactly the received bytes without padding or truncation.

The optional integer `timeout_ms` ranges from 100 to 3000 and defaults to 1000. The budget includes queueing, transmission and waiting for the reply. Allow additional time on the host for CDC delivery and scheduling.

#### Matching and extension rules

- Only one exchange may be outstanding. Reserve opcodes `1E` and `1F` for the 4 B handshake. Screen matches `1E token A5 5A` to `1F token A5 5A` by token. TX assigns the PONG sequence. The host cannot send PONG. Passthrough PING does not replace the maintenance heartbeat.
- TX and the caller can define other opcodes without registering them on Screen. The reply must echo the request sequence. Check the opcode, group, transaction ID, length and command result at the caller. After each TX enumeration, the first extension sequence may be any nonzero u16. Advance by 1–32767 modulo 65536 and skip zero. Both formats share the extension sequence, so use one format per enumeration. OTA, pairing, logs and shipping mode retain their dedicated commands.
- TX 1.1.0.131 accepts 4 B requests. For `18 group 00 00`, the reply is `19 group data`. Groups `01`–`05` return 15, 6, 12, 9 and 18 B respectively. A 2 B header alone means data is unavailable. For joystick calibration (`1C`/`1D`), the caller tracks the transaction and sample acknowledgments. Use a fresh CTL1 ID for each poll while keeping the same TX transaction ID.
- An `ok` reply confirms receipt of a matching frame. Verify the final effect of system actions (`1A`/`1B`) separately. Confirm the target and obtain user confirmation through a trusted interface before clearing a binding or restoring factory settings. If TX restarts immediately, Screen can still deliver a complete reply received before disconnect to the original host connection. Disconnection alone leaves the result unknown.
- Maintenance contention returns `busy`. Invalid arguments return `invalid_argument`. Oversized request strings cause a frame-level rejection. Repeating the same request ID uses the CTL1 cache. Screen pauses IMU events while waiting and does not automatically resend an unanswered request. After `outcome_unknown` or a lost reply, check the actual state before retrying any non-PING command that may have reached TX.

Run the [CTL1 checks](../../components/sv_hostlink/tests/run_v7_ctl1.py), [codec and session checks](../../components/sv_mic/tests/run_v7.py) and [USB worker checks](../../components/bsp/tests/run_tx_usb_worker.py) offline. Verify variable-length POGO exchanges and hot plugging on both boards.

### V7 RX audio diagnostics

The RX drives BCLK on PA2, WS on PA0 and serial data on PB11, connected to P4 GPIO43, GPIO42 and GPIO41. I²S0 receives Philips-format frames with two 16-bit slots. At 32 kHz, 32 clocks per frame give a 1.024 MHz BCLK. RX IIS channel 1 identifies the data line. RX duplicates mono audio in both slots and P4 uses the left slot.

`ESP32P4/diag.i2s.read` returns the configured `rate_hz` and cumulative frame pairs in `frames` for this generation. V7 may add a read-only `window` measured before slot selection, resampling and USB zero fill.

```jsonl
{"id":2,"target":"ESP32P4","method":"diag.i2s.read","args":{}}
{"id":2,"target":"ESP32P4","method":"diag.i2s.read","ok":{"generation":7,"rate_hz":32000,"frames":320000,"timeouts":0,"errors":0,"window":{"duration_us":500000,"frames":16000,"dma_hz":32000,"age_ms":3,"left_peak":36,"right_peak":36,"left_rms_milli":1200,"right_rms_milli":1200,"different_frames":0}}}
```

The window spans about 500 ms. A gap over 100 ms between reads resets the baseline. Accept an absent window on V6, older firmware, incomplete measurement, a read error, a generation change or a snapshot at least one second old.

| Window fields | Meaning |
| --- | --- |
| `duration_us`, `frames`, `dma_hz`, `age_ms` | Elapsed time, sample pairs, DMA frame rate estimated from monotonic time, and time since the window ended. Scheduling affects the estimate. Measure the physical clock and phase at the pins. |
| `left_peak`, `right_peak` | Absolute S16 peak for each slot, 0–32768 |
| `left_rms_milli`, `right_rms_milli` | RMS rounded after multiplying by 1000. A value of 1200 represents 1.2 PCM counts. |
| `different_frames` | Frames with different left and right samples. Both duplicated audio and silence can yield zero. |

### V7 controller commands

Use CTL1 address 2 with `target="TX"`. Enumerate methods with `sys.protocol.list` and read device state before issuing a command. A listed method can still encounter an offline or incompatible controller. Numbers in this table are decimal. Use empty arguments unless specified. [Screen command handlers](../../components/sv_hostlink/src/control/runtime/ctl1_tx_commands.c)

| Method | Arguments and result |
| --- | --- |
| `diag.cursor.read` | Pass `channel` 1 for LED, 5 for IMU or 6 for haptics. The reply includes `channel` and the last ordinary transaction `cursor`. Zero means no history. Query the actual result separately. |
| `diag.link.ping` | A wireless round trip through RX returns a nonzero `token`. Use `TXUSB PING` for the dock connection. |
| `status.battery.refresh` | A matching wireless report returns `valid`, `flags` and, for a valid reading, `percent`. |
| `status.battery.read` / `status.battery.changed` | Cached reading or event. With a sample, `flags` bits 0, 1, 2, 3, 4 and 6 indicate valid, external power, charging, full, low battery and weak external power. |
| `status.voltage.read` | Returns `valid` and, when true, `voltage_mv`. |
| `settings.inactivity.read` / `.set` | Set `minutes` to an integer from 0 to 255. Both methods return the value confirmed by TX. |
| `settings.led.read` / `.set` | Set or read the TX LED setting as Boolean `enabled`. P4 has a separate board LED. |
| `settings.haptic.read` / `.set` | Set or read Boolean `enabled`. Disabling stops playback. Re-enabling leaves previous effects stopped. |
| `imu.stream.read` / `.open` / `.close` | Read `result` 16 closed, 17 warming up, 18 running or 19 fault. Open returns 1 during warm-up or 0 if running. Close returns 0 and cancels calibration. |
| `imu.calibration.start` / `.restart` / `.cancel` / `.read` | Start or restart returns 1 when accepted. Start can return 0 when bias is already available. Cancel returns 0. Read returns 0–99 percent, 100 success, 101 timeout, 102 sampling error, 103 cancelled or 104 uncalibrated. |
| `haptic.effect.read` / `.play` / `.stop` | Read returns 16 idle, 17 starting, 18 playing, 19 fault or 20 unconfigured. Set `effect` to 1 single tap, 2 double tap, 3 confirmation or 4 reminder. Play returns 1 for acceptance. Stop returns 0. Haptics and stationary calibration are mutually exclusive. |
| `haptic.custom.play` | Supply five integers. Use `strength` 1–100%, `frequency_hz` 165–185, `duration_ms` 10–45 per pulse, `count` 1–3 and `interval_ms` 0 for one pulse or 45–250 otherwise. A result of 1 confirms acceptance. Query `haptic.effect.read` for the final state. |
| `imu.sample.read` / `imu.sample.changed` | Latest cached sample or event. `freshness` is `no_sample` without axes, `fresh` or `stale` after 100 ms. `age_ms` starts when P4 receives the sample. |

TX firmware `1.1.0.123` and RX firmware `1.0.0.46` support the persistent motor switch and custom patterns. A disabled motor rejects both playback methods with `haptic_disabled` (AUX `85`, nonretryable). Older peers may time out or reject custom playback. Never substitute a preset or retry unconfirmed playback with a new ID. [V7 wire vectors](../../components/slashvibe_mic_control/tests/v7_wire_test.c)

```jsonl
{"id":7,"target":"TX","method":"settings.haptic.read","args":{}}
{"id":7,"target":"TX","method":"settings.haptic.read","ok":{"enabled":true}}
{"id":8,"target":"TX","method":"haptic.custom.play","args":{"strength":100,"frequency_hz":170,"duration_ms":30,"count":3,"interval_ms":70}}
{"id":8,"target":"TX","method":"haptic.custom.play","ok":{"result":1}}
```

Wireless actions share a worker with docked TX USB exchanges. Wireless requests use serialized UART writes and a 1700 ms board deadline. Battery and IMU snapshot reads use local state. If a write was issued and delivery is uncertain, read the actual state after `outcome_unknown`. AUX errors `80`–`84` map to `invalid_argument`, `unsupported_method`, `busy`, `device_failed` and `stale_transaction`. Inactivity errors 1–3 map to `invalid_argument`, `apply_failed` and `persist_failed`.

#### IMU events and Streaming ownership

Open the IMU stream explicitly on each CDC connection. P4 starts forwarding fresh samples after successfully sending the first Open reply. Repeating Open for an authorized subscription on the same connection and source preserves its authorization and delivery cursor, even if the repeat reply times out. Display streaming, input, audio, haptics and reading cached samples do not start sampling. A snapshot owned by an earlier CDC stream returns `no_sample`. On reconnect, query TX state before opening again.

Each line below is a separate frame. A sample event can arrive while a haptic request awaits its reply. Match replies by connection, ID, target and method. Events use ID zero.

```jsonl
{"id":2,"target":"TX","method":"imu.stream.open","args":{}}
{"id":2,"target":"TX","method":"imu.stream.open","ok":{"result":1}}
{"id":3,"target":"TX","method":"haptic.effect.play","args":{"effect":1}}
{"id":0,"target":"TX","method":"imu.sample.changed","seq":1,"event":{"freshness":"fresh","age_ms":3,"sample_sequence":42,"received":1,"gaps":0,"ax":100,"ay":-200,"az":1000,"gx":125,"gy":-1250,"gz":0}}
{"id":3,"target":"TX","method":"haptic.effect.play","ok":{"result":1}}
{"id":4,"target":"TX","method":"imu.stream.close","args":{}}
{"id":4,"target":"TX","method":"imu.stream.close","ok":{"result":0}}
```

`seq` spans the CTL1 connection. TX `sample_sequence` wraps modulo 256. Acceleration `ax/ay/az` is in mg including gravity. Angular velocity `gx/gy/gz` is in units of 0.01 degrees/s. Deduplicate by `received` within an acquisition period. Calibration pauses reporting. Closing or reopening the stream, calibration, a source change or a sampling gap of at least 500 ms resets the sequence baseline.

TX samples nominally at 50 Hz. P4 sends at most one event per CDC poll and checks the 40 ms age limit again after encoding. Age starts at UART decode and excludes preceding wireless and UART delays. Pending replies take priority. Events can interleave with haptic playback, stop, ping and selected reads. Stream changes, calibration operations, mode changes and maintenance can defer them.

- With exactly two pending consecutive samples and no new sequence gap, P4 can send the older one first if it is still fresh and the last successful send was under 60 ms ago. P4 then shortens the next poll wait. Samples decoded at 0 and 20 ms can arrive at 25 and 26 ms. Accept both even though arrivals are less than 20 ms apart.
- With more backlog, a sequence gap or a stall of at least 60 ms, P4 skips to the latest sample. Only a busy result with zero bytes written permits retry, after 2, 5 and 10 ms. A newer sample supersedes the previous one. Expiry or retry exhaustion retires the candidate. A partial write quarantines the connection. Only successful writes advance the event sequence.

The first Open in a Streaming session checks TX state. A stream already warming up or running is borrowed. If the stream is closed, Screen confirms that calibration is idle before opening it. Repeating `streaming` or changing plugins within a session preserves ownership. A plugin should close its stream when done. Inactivity, KEY4 and a pause in JPEG traffic do not end the subscription.

An Open issued from a confirmed closed state leaves this session responsible for cleanup even if the outcome is unknown. Reading back 17 or 18 alone cannot authorize events. A later successful Open preserves the original cleanup responsibility. If the session exits first, Screen checks the same controller's stream and calibration state and skips Close if the stream is already closed.

On display exit or CDC loss, Screen fences old events and asynchronously queries TX. It stops only session-owned effects that are starting or playing and closes only a session-owned stream with idle calibration. Explicit Close cancels calibration. Display mode replies confirm display state only. During cleanup, remote requests can return `busy`. A different controller or a new display session prevents old cleanup from affecting new resources. Unconfirmed cleanup after bounded retries increments the failure counter. [Delivery policy](../../components/sv_hostlink/src/control/runtime/ctl1_imu_events.c) · [Ownership](../../components/sv_hostlink/src/control/runtime/ctl1_streaming_session.c)

#### IMU delivery diagnostics

Discover `ESP32P4/diag.imu.read` on V7. This local query leaves the stream and counters intact. Older firmware may omit fields or lack the delivery and cleanup behavior above.

```jsonl
{"id":9,"target":"ESP32P4","method":"diag.imu.read","args":{}}
{"id":9,"target":"ESP32P4","method":"diag.imu.read","ok":{"generation":8,"streaming":true,"received":1490,"gaps":10,"published":1488,"coalesced":2,"usb_busy":0,"worker_deferred":0,"max_interval_ms":40,"cleanup_pending":false,"cleanup_failures":0}}
```

| Fields | Scope and meaning |
| --- | --- |
| `generation`, `streaming` | CDC generation and eligibility for IMU events. Check `display.mode.read` for the display mode and `imu.stream.read` for TX state. |
| `received`, `gaps` | Valid samples received by P4 and estimated missing TX periods within the acquisition period |
| `published`, `coalesced` | Successful event writes and received samples skipped between those writes on this CDC connection |
| `usb_busy`, `worker_deferred` | Busy attempts and worker deferrals, counted separately from sample loss |
| `recovered`, `skipped`, `expired` | Successful predecessor sends, backlog skips and expired candidates. These overlap with `coalesced`. |
| `exhausted`, `failed` | Exhausted busy retries and other event failures on this connection |
| `uart_single`, `uart_double`, `uart_burst` | UART reads delivering one, two or at least three valid samples since link reset |
| `uart_max_bytes`, `uart_max_us` | Largest such read and longest read duration, including the wait for its first byte |
| `max_interval_ms` | Maximum interval between successful writes within one acquisition period on this connection |
| `cleanup_pending`, `cleanup_failures` | Pending resource cleanup and cumulative unconfirmed cleanups since boot. Recheck both the failure count and device state after exit. |

Take fresh unsigned 32-bit counter baselines on reconnect, reboot or acquisition restart. Measure delivery at the host using only fresh, unique events in the same interval. Exclude synchronous reads and stale frames. [Diagnostics](../../components/sv_hostlink/src/control/runtime/ctl1_cdc.c) · [Host tests](../../components/sv_hostlink/tests/v7_ctl1_test.c)

### Device speaker volume

Target `ESP32P4`. After each successful hello, send `settings.screen.read` with empty arguments and match its response to the connection and request. A supported device returns both fields below in `ok.values`.

| Field | Meaning |
| --- | --- |
| `speaker_volume_bps` | Integer linear PCM gain from 0 to 10000. 0 mutes, 5000 halves amplitude and 10000 is unity |
| `speaker_volume_state` | `unset` means no stored record and defaults to 10000. `set` reports the applied value, with persistence reported separately. `unavailable` returns the actual gain and rejects new volume writes |

Send volume by itself in `changes`, using the revision read on the current connection. Other settings share the revision. Keep one write in flight and coalesce slider changes to the most recent target.

```json
{"id":18,"target":"ESP32P4","method":"settings.screen.apply","args":{"expected_revision":12,"changes":{"speaker_volume_bps":5000}}}
```

Negative and fractional values cause `sys.frame.reject` / `bad_frame`. Strings, out-of-range integers, mixed updates and writes to the state field return `invalid_argument`. Treat `pending` as applied at runtime with persistence unconfirmed. Use a fresh read ID and confirm `state=set`, the requested value and `persistence=stored` together. Reusing an ID may return the original pending result. For `conflict`, `busy`, `outcome_unknown`, timeout, or disconnect, read actual state before retrying. Drop queued slider changes from old connections. An `unavailable` record disables writes and automatic initialization. A failed or mismatched readback leaves persistence unconfirmed.

NVS stores the new gain and revision in `sv_settings/volume_v1`. Startup reads it separately from `sv_settings/config` and uses the newer valid revision. The old slot can still read `config`. Missing records report `unset`. Detectable record or storage errors report `unavailable` and retain the record. NVS may surface some corruption as `ESP_ERR_NVS_NOT_FOUND`.

A compatible Mac uses host gain when both volume fields are absent. A single missing or invalid field is an unknown value. Simulator also keeps host-side gain. On the first `unset` result with `persistence=stored`, a compatible Mac can migrate its prior slider gain using `round(clamp(position, 0, 1)^2 * 10000)`. 25% maps to 625 and 0% to 0. Once the matching CDC and UAC2 device reports its stored gain, the Mac sends plugin PCM at original amplitude. Screen applies gain before I²S to Agent Monitor cues and Streaming playback. The macOS system volume and mute for `SV Speaker` apply to USB audio input to Screen. [Settings handler](../../components/sv_hostlink/src/control/runtime/ctl1_settings.c) · [NVS storage](../../components/sv_settings/src/slashvibe_settings_storage.c) · [Speaker playback](../../components/bsp/src/speaker/speaker_playback.c)

### Controller dock

Target `TX`. Both the read and the event carry the same object:

```json
{"docked":true,"at_ms":523410}
```

| Field | Meaning |
| --- | --- |
| `docked` | `true` when a USB device has enumerated on the dock's POGO USB. `false` when the bus is empty with healthy POGO power. `null` when Screen cannot tell |
| `at_ms` | Screen monotonic milliseconds (u32, since boot, wraps) when `docked` last changed. `0` means unchanged since boot. Compare only with values from the same boot |

`docked` is `null` while POGO power is off, faulted, in its fault cooldown or settling, and for 1500 ms after power becomes ready while the bus is still empty. Builds without the TX USB runtime always report `null`. A controller that sits on the dock but fails to enumerate reads as `false`. Screen never reports `false` because of a power problem.

After each hello, read `TX/status.dock.read` for the initial value. Screen also sends `status.dock.changed` once on every new binding with the current value, including `null`, then only when `docked` changes. It checks every 100 ms, so a pickup reaches the host within about 200 ms. Events are best effort. A busy link retries on later checks, and `at_ms` still names the change time. During Screen or TX OTA, events pause through a 10 s reboot guard. A read-only TX version query alone does not start a pause.

For dock reporting, each queued TX BEGIN, DATA, END or ABORT and each fresh active or BUSY status refreshes an 11 s activity window. A matching QUERY or ABORT reply with RUNNING and offset zero ends that window early. If an update goes silent, the window expires and the 10 s guard runs even when maintenance still requires reconciliation. Cached status cannot extend the pause. This timeout affects dock reporting only. After the pause, Screen reports the current state if it changed. Intermediate changes may be coalesced. `TX/status.dock.read` remains available.

The source is the passive device count the USB host worker already keeps. It does not activate the TX maintenance runtime or send TX heartbeats. Older firmware lists neither name in `sys.protocol.list`. Treat the state as unknown there. [Dock tracker](../../components/bsp/private/mic_tx_usb_dock.h) · [CTL1 handler](../../components/sv_hostlink/src/control/runtime/ctl1_dock.c) · [Host test](../../tests/host/controller_dock/dock_test.c)

## Address 5 maintenance

A request starts with operation u8, nonzero sequence u16 and argument u32, then up to 512 B of data. A result starts with type u8, original operation u8 and sequence u16. Match results to the original request and connection.

| Request | Body |
| --- | --- |
| `01` capabilities | Argument 0 for basic capabilities or 1 for Screen layout, empty data |
| `10–14` Screen OTA | BEGIN, DATA, END, ABORT, STATUS. BEGIN takes image size and raw 32 B SHA-256. DATA takes offset and 1–512 B. Others use zero argument and empty data |
| `20–24` TX OTA, `50–54` RX OTA | BEGIN, DATA, END, ABORT, QUERY. BEGIN takes image size, then CRC16 u16, revision u32 and raw 8 B product ID. DATA takes offset and 1–192 B. Others use zero argument and empty data |
| `30` / `33` | Capture or capture status, zero argument and empty data |
| `40–45` RGB565 diagnostic image | BEGIN, DATA, SHOW, CLEAR, ABORT, STATUS. BEGIN takes total size and CRC32 u32. DATA takes offset |
| `70` OTA display | Argument 0 clear, 1 connecting, 2 updating, 3 verifying, 4 complete, 5 failed. Data is target (0 none, 1 P4, 2 TX, 3 RX), ordinal, count and reserved zero (all u8). Affects display only |

| Result | Body after the four-byte header |
| --- | --- |
| `80` ACK | Argument u32 and accepted length u16. Screen BEGIN echoes size and 32, DATA echoes offset and length, END reports total written and 0 |
| `81` ERROR | Error i32 followed by UTF-8 reason |
| `82` STATUS / `83` DONE | STATUS gives active and finished u8, written and expected u32, then slot name. DONE belongs to END and gives total written u32 and target slot name |
| `84` TX/RX status | State and detail u8, next offset u32, max chunk u16 and revision u32 |
| `85` capabilities | Max chunk u16 and flags u16. Bits 0–2 are Screen, TX and RX OTA. Bits 4–6 are OTA display, diagnostic image and screenshot. Layout response sets bit 7 and adds slot capacity u32 at offset 8, a raw 32 B layout SHA-256 at 12 and a profile string at 44 |
| `87` image status | Receiving and visible u8, written and total u32 |
| `88–8B` screenshot | BEGIN gives screenshot ID u32, physical and logical dimensions and rotation u16, pixel width and format u8 (1 means RGB565 LE), image size and CRC32 u32. DATA has offset u32 and 1–512 B of pixels. DONE has CRC32 u32. STATUS has busy u8 |

### Verification display for standalone TX or RX updates

For an individual TX or RX update outside the `0x70` workflow, Screen records the target and revision from BEGIN. `REBOOT_PENDING` after END means the endpoint is preparing to restart. Screen uses replies to the host's existing QUERY requests. A reconciliation query after END can also advance the display to verification if the END reply was lost. This adds no polling or automatic END retry.

Only replies for the current update count. Screen starts the confirmation timer when the endpoint reports `RUNNING`, `detail=0`, `next_offset=0`, `max_chunk=192` and the requested revision. Matching replies must span at least 12 seconds before Screen hides the verification page and restores input. A mismatched state or revision, a host disconnect or a gap of more than three seconds between matches resets the timer. For example, the TX status body for version `1.1.0.131` is `00 00 00 00 00 00 C0 00 83 00 01 01`, excluding the reply header.

After 125 seconds without write progress or 125 seconds without confirmation in verification, Screen asks the user to check the Mac and returns to the previous page five seconds later. The display timeout preserves maintenance ownership, any pending END and the host activation journal. Batch updates use `0x70`. Screen firmware updates still require the boot health checks below. [Controller OTA tests](../../components/sv_hostlink/tests/run_controller_ota.py) · [Display tests](../../components/sv_ui_runtime/tests/run_ota_display.py)

### Firmware admission and rollback

V6 and V7 each have two 8128 KiB (`0x007F0000`) application slots. Screen validates and hashes 3072 B of partition data at `0x8000`. The layout SHA-256 is `dd46f8c28cfa1d5383f756166531fd25f1d62ae55772b3f506ab6d6764aa3da3`. Verify the image hash, layout hash, profile and slot capacity against fresh `01 arg0=1` /`85` results in the current exclusive connection. Migrate 6 MiB and earlier layouts through standard ESP-IDF ROM flashing, which preserves NVS.

When DATA acknowledgment is missing, reconcile with STATUS. Persist the activation journal before END. END acknowledgment and DONE establish the transport outcome. After reconnect, confirm identity, version, ELF hash, both slots and healthy boot. Keep the journal and pause new writes if the result is unknown. An in-flight transfer expires after 15 seconds without progress.

Retired IDs retain their historical meanings. Address 1 `34–38` was sound upload. Address 5 `60–64`, result `86` and capability bit 3 were UI asset OTA. `recovery_enter` and SVBIN `8F` /`90` are retired. An older `mode=recovery` device requires a ROM flash to migrate. [OTA lifecycle](ota.md) · [ROM flashing](rom_flash_v6.md) · [Maintenance codec](../../components/sv_hostlink/src/maintenance/maintenance_frame.c)

## Vendor JPEG

After CTL1 enters `streaming`, send one complete Baseline JPEG at a time through Vendor interface 5 (class `FF`, endpoint `04`). The 800 × 480 logical frame is rotated and encoded as 480 × 800. The cover hides x 755–799 of the logical frame, so keep content in x 0–754. Each frame starts at a USB packet boundary with a 16-byte header.

| Offset | Field |
| --- | --- |
| 0 | CRC16 u16, send zero |
| 2 | Type u8 (3 for JPEG) and command u8 (0) |
| 4 | X and Y u16, both zero |
| 8 | Width 480 and height 800, u16 |
| 12 | u32 with size (1–327680 B) in the high 22 bits and wrapping frame ID in the low 10 |
| 16 | JPEG data |

Confirm presentation using the screen or diagnostic counters. If a partial frame is abandoned, stop sending and cycle through `agent_monitor` before reentering `streaming`. Display exit, USB bus reset and OTA close out in-flight frames. [Header parser](../../components/sv_streaming/udisp.c)

## UAC2

AudioControl uses interface 2. Both directions carry mono S16LE PCM and use AudioStreaming alternate settings to start and stop. The microphone source is RX-to-P4 I²S. HostLink message `2A` reports dictation state and cues.

| Direction | Interface and endpoints | Clock | Sample rate |
| --- | --- | --- | --- |
| Speaker | 3, isochronous OUT `03` and feedback IN `85` | `05` | 48 kHz default, 44.1 kHz selectable |
| Microphone | 4, isochronous IN `84` | `04` | 32 kHz fixed |

Speaker `GET_RANGE` returns both discrete rates in ascending order. Set the rate with `SET_CUR` in alternate setting 0 before switching to alternate setting 1. While streaming, the speaker only accepts its current rate. Feedback tracks the selected speaker rate. The microphone clock stays at 32 kHz.

At high speed, V7 speaker OUT `03` uses `bInterval=4` (1 ms), compared with V6 `bInterval=1` (125 µs). The V7 nominal packet at 48 kHz is 96 B, with a maximum of 98 B. Most packets at 44.1 kHz are 88 or 90 B. High-speed feedback IN `85` is polled every millisecond and reports samples per 125 µs microframe. Both boards use a 1 ms full-speed interval. Read the descriptors on each enumeration.

| Request | Setup bytes | Data bytes |
| --- | --- | --- |
| Read default speaker clock | `A1 01 00 01 02 05 04 00` | `80 BB 00 00` |
| Select 44.1 kHz | `21 01 00 01 02 05 04 00` | `44 AC 00 00` |
| Read microphone clock | `A1 01 00 01 02 04 04 00` | `00 7D 00 00` |
| Read microphone mute | `A1 01 00 01 02 12 01 00` | `00` unmuted, `01` muted |
| Mute microphone | `21 01 00 01 02 12 01 00` | `01` |

Older V6 versions share clock `04` at 32 kHz. Plugin application PCM still reaches the Mac at 32 kHz. The Mac's USB playback follows the negotiated device format. Verify enumeration, startup latency, audio quality, both speaker rates and sustained full duplex on each board. [Descriptors](../../components/usb_device_uac/tusb_uac/uac_descriptors.h) · [Clock control and receive ring](../../components/usb_device_uac/usb_device_uac.c)

### Speaker controls and microphone capture

Both profiles expose speaker Feature Unit `02`. Master channel 0 and mono channel 1 store separate mute and volume settings. Muting either silences output. Combine both attenuations before applying device gain. Each volume is signed in 1/256 dB units, accepting whole steps from −50 through 0 dB and `00 80` for negative infinity. Invalid writes leave the previous value intact. Setting the same value twice applies it once.

| Control | Setup bytes | Data bytes and expected result |
| --- | --- | --- |
| Mute master | `21 01 00 01 02 02 01 00` | `01`, output muted |
| Unmute mono channel | `21 01 01 01 02 02 01 00` | `00`, master still muted |
| Master −10 dB | `21 01 00 02 02 02 02 00` | `00 F6`, mute state preserved |
| Mono channel −51 dB | `21 01 01 02 02 02 02 00` | `00 CD`, rejected |

The microphone reads 10 ms batches by default with one 15 ms wait budget per batch. Missing samples are padded with silence. While USB alternate setting 1 stays active, Screen sends silence during maintenance and reacquires capture afterward. Suspend and resume discard software FIFO data and old preroll. Packets already submitted to DMA may still arrive. The first normal stream retains preroll.

### V7 clock drift compensation

Screen reserves I²S RX resources at startup and enables DMA immediately before creating the capture task. The microphone worker forwards the remaining PCM sample count after each batch. The IN completion path uses that count to adjust the TinyUSB FIFO threshold without reading task queues in the interrupt. At 32 kHz, a 1 ms packet can contain 31, 32 or 33 complete mono samples (62, 64 or 66 B).

Speaker playback uses asynchronous feedback and primes two periods of 192 samples. A short tail can drain after one idle period. If the buffer stays below 240 samples or above 432 samples for 16 consecutive full periods, the worker consumes 191 or 193 samples respectively and linearly interpolates 192 samples for I²S. It then resets the streak. Ordinary periods pass through unchanged. This correction preserves USB packet sizes. `uac_rx` and `uac_written` count corrected frames delivered to the playback task and written to the device. Use `uac_usb_bytes` for USB input volume. [Clock adjustment](../../components/usb_device_uac/tusb_uac/uac_clock_control.h)

### Audio diagnostics

Address 4 command `SVDBG:HOSTLINK AUDIO_DIAGNOSTICS` exposes these cumulative counters. Compare unsigned 32-bit deltas within one boot. Reads leave counters intact. Older firmware may omit fields.

| Counter | Meaning |
| --- | --- |
| `i2s_rx_queue_overflows` | Full I²S capture DMA completion queues |
| `mic_zero_samples` | Mono zeros inserted during capture, including startup and maintenance silence. Excludes initial USB prefill. |
| `mic_short_reads` | USB IN reads shorter than requested. Only complete samples are submitted. |
| `spk_failed`, `spk_empty` | Failed OUT transfers and successful zero-length packets |
| `spk_rearm_failed` | Failed submission of the next OUT receive, which can coincide with a failed transfer |
| `spk_overwritten_frames` | Old PCM frames overwritten when the ring fills. Excludes tails discarded on close. |
| `spk_expand`, `spk_shrink` | Batches expanded or reduced by one sample during drift correction |

On V7, `SVDBG:MIC` counts `i2s_frames` in 5 ms blocks of 160 samples at 32 kHz. `diag.i2s.read` already counts frame pairs. `SVDBG:STATUS AUDIO` reports `uac_tx_queue_overflows` over the I²S TX driver's entire boot. Measure USB losses and audible dropouts independently.

Run `python3 -B components/sv_mic/tests/run_v7.py` for PCM, maintenance recovery, speaker controls, close retries and diagnostic output. After ESP-IDF resolves the pinned TinyUSB dependency, run `sh components/usb_device_uac/tests/tinyusb_host/run.sh` to check short reads, suspend cleanup and OUT error handling in TinyUSB Audio and FIFO code.

### Microphone mute

Microphone Feature Unit `12` (`02` in a microphone-only build) declares one read-write master mute (channel 0) and no volume. macOS shows it as the `SV Mic` input mute (`kAudioDevicePropertyMute`, input scope, main element). Other selectors, channels and `GET_RANGE` stall.

While muted, the stream keeps running at the same clock and packet size and carries all-zero PCM. Opening and closing the stream keeps the mute. Boot, USB attach and detach, including a bus reset, clear it. Every app that records from `SV Mic` then receives silence. SlashVibe dictation needs nonzero audio within 2 s of starting: a dictation forced onto the device microphone by a Screen key fails with no signal, and any other dictation falls back to the system microphone. Whoever sets the mute must clear it. Read the state with `GET_CUR` or the `mic_muted` field of `SVDBG:HOSTLINK AUDIO_DIAGNOSTICS`.

Older firmware declares no microphone controls, so macOS reports no mute. Changing the declared controls changes the configuration descriptor. macOS rereads it only on enumeration, so a running device needs a replug or reboot after the firmware update.

## RX and TX

The RX UART operates at 1,000,000 baud, 8N1. Each board selects its AC710-compatible codecs separately for RX UART and TX USB. Each version-1 COBS record ends with a zero delimiter. Decoded fields are version and channel u8, nonzero sequence and payload size u16, payload, and CRC32C u32 covering header and payload.

| Channel | P4 ↔ RX UART | P4 ↔ TX USB CDC |
| --- | --- | --- |
| 1 | 4 B control | [Control exchanges](#docked-tx-usb-control-exchange) with 1–32 B payloads. PING and PONG are each 4 B. |
| 2 | 1–197 B OTA payload | Up to 197 B outbound, up to 13 B status inbound |
| 3 | 4 B battery and status | Battery uses the RX path |
| 4 | 8 B wired pairing | 8 B wired pairing |
| 5 | V7 IMU, 4 B controls or 13 B samples from RX | Debug logs |
| 6 | V7 haptics, 4 B requests or 8 B custom playback requests and 4 B replies | V6 shipping mode only |

RX control carries a version/type byte with one nibble each, a nonzero internal sequence, event ID and event value. Type 1 is control and 2 is status. Battery query is `11 <seq> 00 00` on channel 3. Reports and change events use `12` and `13`, followed by sequence, percentage and status bits. Bit 0 indicates a valid sample. Invalid percentage is `FF`.

P4 asserts DTR/RTS after TX enumeration and requires two valid PING replies. The bridge matches each response to the current request and connection. Verify DATA with `next_offset`. If END is uncertain, retain the activation journal and reconcile the device state with QUERY before any further action. OTA bridge deadlines are 7 seconds for ordinary requests, 8 for BEGIN and 9 for END. On V6, `queued` acknowledges admission to shipping mode. Confirm the final result with `SHIP_STATUS` for the original operation. [RX control](../../components/slashvibe_mic_control/README.md) · [TX maintenance](../../components/slashvibe_tx_usb_maintenance/README.md)

The receiver delivers the controller input baseline on connection or source change. Subsequent samples include the full KEY1–KEY4 state and one of five joystick positions. Last-key release and joystick centering count as changes. A steady hold may remain silent. Report source invalidation explicitly. P4 sends no per-input acknowledgment.

### V7 controller commands over RX UART

These hexadecimal payloads use UART v1 framing. Each channel and direction has its own nonzero outer sequence. `lo hi` encodes a little-endian u16 transaction ID unless the table specifies a measurement. Channel 2 accepts 1–197 B outbound and 13 B inbound. Input reports use channel 1 payload `11 seq id value`, independently of control replies.

| Channel | P4 to RX | RX to P4 |
| --- | --- | --- |
| 1 | `1E token A5 5A` with a nonzero token | `1F token A5 5A` |
| 1 | LED read `40 lo hi 00`, write `41 lo hi on` | Same action and transaction ID, then `10` off or `11` on |
| 1, 5, 6 | `4F 00 00 tag` with a P4-generated tag | `4F lo hi tag` updates the cursor without replaying the last action |
| 3 | Battery `11 seq 00 00` | Only matching `12 seq percent flags` completes refresh. Background polls share the sequence counter. Events `13 seq percent flags` independently update the cache. |
| 3 | Voltage `14 seq 00 00` | `15 seq lo hi` in mV, `FF FF` invalid |
| 3 | Inactivity read `16 seq 00 00`, write `18 seq min 00` | `17 seq min 00` or `19 seq min err`. Match action, sequence and written value. Battery reports cannot complete this request. |
| 4 | Pair using 8 B on TX USB and RX UART. Set START value to zero on both. | Both endpoints confirm pairing. |
| 5 | Actions `20`–`26` read, open or close the stream, start, restart or cancel calibration, or read calibration, respectively. Append `lo hi 00`. | Same action and transaction ID, then result. Samples arrive independently. |
| 6 | State `30 lo hi 00`, play `31 lo hi effect`, stop `32 lo hi 00` | Same action and transaction ID, then result |
| 6 | Motor permission `33 lo hi FF`. Replace `FF` with `00` to disable or `01` to enable. | `33 lo hi 10` disabled, `33 lo hi 11` enabled or an error |
| 6 | `34 lo hi strength frequency_hz duration_ms count interval_ms`, one byte per field | `34 lo hi 01` accepted or an error |

For transaction 3, the three-pulse example above encodes as `34 03 00 64 AA 1E 03 46` and receives `34 03 00 01`. Only the channel 6 outbound `34` command uses an 8 B haptic payload. P4 validates argument types and ranges, allocates transaction IDs and constructs the UART frame. Reusing a CTL1 ID with changed arguments produces `id_reused`. Reusing a TX transaction ID with changed arguments produces `84`.

LED, IMU and haptics each use an independent cursor. Synchronize before the first command, after exhausted retries, a source change or `84`. Match the channel and nonzero tag, including its high bit. Cursor zero means no history. Ordinary transaction IDs advance from 1 through 65535 and wrap to 1. RX supplies no radio connection generation. Reconnecting TX clears its duplicate cache.

Retry cursor synchronization, queries and idempotent actions with identical bytes every 250 ms, up to three sends including the first. Send playback and calibration start or restart once. After 250 ms without confirmation, treat the outcome as unknown and query state. Send ping and power requests once with a 750 ms timeout. [AUX codec](../../components/slashvibe_mic_control/sv_ac710_aux.c) · [TX control link](../../components/sv_mic/src/device/tx_control_link.c)

Each IMU sample has one modulo-256 sequence byte and six signed little-endian 16-bit axes. `2A 64 00 38 FF E8 03 7D 00 1E FB 00 00` encodes sample 42 above. TX targets a 20 ms cadence without application ACKs. Opening the stream with `21 01 00 00` on channel 5 at outer sequence 1 produces `04 01 05 01 02 04 03 21 01 01 05 A8 F9 92 56 00`.

V7 omits `status.hall.read`. Legacy `SVDBG:HALL QUERY` and `SVDBG:HALL LED 0|1` map to LED reads and writes with Hall disabled and measurements invalid. Hall START, CANCEL, RANGE, STREAM and SAMPLE are unsupported. `TXUSB PAIR` accepts an omitted range or zero. `PAIR_STATUS` omits `requested_hall_range_mv`. Shipping commands return the legacy `TXUSB usage=` response without forwarding a shipping request. V6 retains Hall and shipping mode.

### Docked TX USB reconnection on V6 and V7

Screen immediately tries to close the TX USB handle. On failure it retains the handle and waits at least 20, 40, 80, 160 and 320 ms after successive failures, then at least 500 ms per retry. Persistent power loss, a stop request or repeated disconnect notifications cannot shorten these delays. A successful close resets the backoff. Screen stays closed while stopped. With stable power, a disconnect starts a separate 250 ms delay before reopening. Close retries never resend OTA END. [USB worker timing tests](../../components/bsp/tests/run_tx_usb_worker.py)

### V7 docked TX logs

V7 enables `CONFIG_SLASHVIBE_TX_USB_LOG_READ` by default. P4 forwards channel 5 only on request. If this option and `CONFIG_DEBUG_LOG_ENABLE` are both disabled, `SVDBG:TXUSB LOG` returns `queued=0 result=ESP_ERR_NOT_SUPPORTED`. TX must run a `prepare-iic` build with `TCFG_SV_IIC_DEBUG_ENABLE`, which is disabled in ordinary builds. Check the actual build options independently of the version. RX is outside this path. [Screen logging options](../../components/debug/Kconfig)

On address 4, confirm `TXUSB STATUS` reports `state=READY usb_now=1 protocol=1`, then send `SVDBG:TXUSB LOG`. A response of `queued=1 result=ESP_OK` admits one batch. Read data from `SVDBG:TXLOG`. Pairing, upgrades and heartbeats take priority. USB request `01 4C 4F 47` returns at most eight frames with the same request sequence. Each 13 B response contains `81 count flags dropped_lo dropped_hi data[8]`. Consume only the first `count` bytes. Flag bits 0 and 1 mean more data and a prior buffer overflow respectively. Reading drains the TX buffer. A timeout leaves its contents unknown.

For example, `hex=5b4442475d5b4949` contains only `[DBG][II`. Assemble complete lines across batches. For U31 `[DBG][IIC]` lines, interpret CHRG_N/STDBY_N only when CFG=3, POL=0 and input bits agree. Values 0/1 indicate charging, 1/0 complete, 1/1 inconclusive external power and 0/0 an abnormal combination. IN_ERR or negative CFG or POL signals a failed read. Measure charging current separately.

Run `python3 components/sv_hostlink/tests/run_v7_ctl1.py` for offline CTL1 checks. Verify radio disconnects, motor response, stationary calibration, sustained recording with IMU active and concurrent USB traffic on V7 hardware.

## Wire examples

The [Waiting vectors](../../tests/host/waiting_protocol/vectors.json) cover TLVs, snapshot transactions and address 1 payloads. In snapshot 103, task 2 shows multiple-choice question 501, the second of three questions. Field 9 is `09 06 00 01 03 02 00 03 00`, permitting Skip and Open. The KEY2 and KEY3 reports start with `19 04 02 22 00` and `19 04 04 44 00`. The `skip` vector uses operation ID 7 and the `skip_failed` vector carries its rejection. Run `python3 tests/host/waiting_protocol/run.py` from the SDK root to verify digests, deltas, input reports, actions and replies.

| Message | Payload | Full HDLC frame |
| --- | --- | --- |
| Address 1, screen awake | `33 01 01 00 00` | `7e 03 03 33 01 01 00 00 49 78 ef 75 7e` |
| Address 1, dictation turn 42 starts | `2a 01 01 2a 00 00 00` | `7e 03 03 2a 01 01 2a 00 00 00 15 fc 75 03 7e` |
| Address 5, layout query sequence 1 | `01 01 00 01 00 00 00` | `7e 0b 03 01 01 00 01 00 00 00 e4 32 44 3f 7e` |

Update this reference with changes to direction, ID, fields, byte order, length, capability negotiation, error handling or compatibility. Include updated byte examples or executable vectors and verify both ends. Record the actual firmware version, profile and observed result for integration or hardware validation. [Verification entry points](../../tests/README.md)
