# Screen V6 cross-device protocol

This reference covers the normal Screen application on `real_v6_boe_3_97_no_small` with ESP-IDF `v5.5.4`. It describes the wire behavior of Screen source revision `f4f60d4a6fdada8bfa511e5c29d7e45a757ec1d7`. Use the capabilities advertised by the current device connection. [Development index](../README.md)

## Transport topology

| Link | Transport | Traffic |
| --- | --- | --- |
| Mac ↔ P4 | High-speed USB CDC, Pigweed HDLC | HostLink tasks and input, CTL1, diagnostics, OTA and maintenance |
| Mac → P4 | USB Vendor Bulk OUT | Full-screen Baseline JPEG |
| Mac ↔ P4 | USB UAC2 | RX microphone PCM to the Mac and speaker PCM to Screen |
| P4 ↔ RX | UART | Controller control, status, pairing and RX OTA |
| RX → P4 | I²S | Microphone PCM |
| P4 ↔ TX | POGO full-speed USB host, TX CDC | Maintenance, TX OTA, pairing, logs and shipping mode |
| TX → RX | Internal 2.4 GHz radio | Controller input and wireless audio |

Match CDC, Vendor, and CoreAudio endpoints by physical USB topology. CDC has one reader and one serialized writer. Tools acquire the port only after the app releases it. Workers hand bounded messages or snapshots to the sole LVGL UI task.

## USB CDC and HDLC

The normal V6 application defaults to `303A:40A2` and `SlashVibe V1`. If no serial override is configured, USB uses the factory eFuse MAC as 12 uppercase hexadecimal digits.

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

plugin-switcher-v1 lets Screen show the plugin switcher: single-click KEY4 on any page opens a row of cards, KEY4 again enlarges it to a 3 × 5 overview, the joystick picks, KEY2 enters the focused card, and KEY3 in either view or KEY4 in the overview closes back to the page that was showing. The first card is Agent Monitor; the others are the enabled plugins the Mac lists. Screen owns the selection and reports it. The Mac owns plugin processes, frames and streaming. Status: Screen implementation on `fw/plugin-switcher`; Mac support pending.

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
- HostLink answers each accepted catalog with `2E` event 0 at once, also while a plugin streams. Screen fonts cover Latin text; other characters in names do not render.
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

**`2E` plugin switcher event (P4 → Mac).** Exactly 11 B, sent once, no ACK.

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
| 1 opened | Page shown before KEY4 | If it was streaming, Screen left streaming as a display exit (`display.mode.read` then reports `agent_monitor`) and now shows the switcher | Stop sending Vendor JPEG and treat the display mode as `agent_monitor`. Until event 2 or 3, ignore KEY1–KEY3 and the joystick in `0x19`: forward nothing to plugins and apply no key mapping. Send `2C` and fresh thumbnails |
| 2 closed (KEY3, or KEY4 in the overview) | Page to return to | Closed the switcher. For Agent Monitor it shows the page that was open. For a plugin it keeps the switcher on screen until streaming resumes | For a plugin, set `display.mode.set` `streaming` and send a full frame within 1 s. For 0, nothing |
| 3 selected (KEY2) | Chosen card | Agent Monitor: shows the session list. A startable plugin: waits for streaming as above. A plugin with `cannot_start`: shows its name and `Can’t start` | For a plugin, switch the source to it, set `streaming`, send a full frame within 1 s and update `shown`. For 0, set `agent_monitor`, stop the plugin stream and set `shown` to 0 |

- Screen waits up to 1500 ms for streaming to start after events 2 and 3. If it does not, Screen shows Agent Monitor. Screen never enters streaming on its own; only `display.mode.set` does.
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
| `TX/status.battery.read` / `status.hall.read` | Battery or Hall status from the RX link. Battery updates can arrive as `status.battery.changed` |
| `TX/status.dock.read` | Empty object. Whether the controller sits on the dock, see below. Changes arrive as `status.dock.changed` |

The firmware bounds display mode changes at 1500 ms and settings writes at 3000 ms. [Registered queries](../../components/sv_hostlink/src/control/runtime/ctl1_queries.c)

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

After each hello, read `TX/status.dock.read` for the initial value. Screen also sends `status.dock.changed` once on every new binding with the current value, including `null`, then only when `docked` changes. It checks every 100 ms, so a pickup reaches the host within about 200 ms. Events are best effort. A busy link retries on later checks, and `at_ms` still names the change time. Events pause during a Screen or TX OTA and for 10 s after it ends, because TX reboots then. After the pause, Screen sends the current value if it differs from the last one sent. A pickup inside that window reaches the host when the pause ends.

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

### Firmware admission and rollback

Both V6 application slots have 8128 KiB (`0x007F0000`). Screen validates and hashes 3072 B of partition data at `0x8000`. The layout SHA-256 is `dd46f8c28cfa1d5383f756166531fd25f1d62ae55772b3f506ab6d6764aa3da3`. Verify the image hash, layout hash, profile and slot capacity against fresh `01 arg0=1` /`85` results in the current exclusive connection. Migrate 6 MiB and earlier layouts through standard ESP-IDF ROM flashing, which preserves NVS.

When DATA acknowledgment is missing, reconcile with STATUS. Persist the activation journal before END. END acknowledgment and DONE establish the transport outcome. After reconnect, confirm identity, version, ELF hash, both slots and healthy boot. Keep the journal and pause new writes if the result is unknown. An in-flight transfer expires after 15 seconds without progress.

Retired IDs retain their historical meanings. Address 1 `34–38` was sound upload. Address 5 `60–64`, result `86` and capability bit 3 were UI asset OTA. `recovery_enter` and SVBIN `8F` /`90` are retired. An older `mode=recovery` device requires a ROM flash to migrate. [OTA lifecycle](ota.md) · [ROM flashing](rom_flash_v6.md) · [Maintenance codec](../../components/sv_hostlink/src/maintenance/maintenance_frame.c)

## Vendor JPEG

After CTL1 enters `streaming`, send one complete Baseline JPEG at a time through Vendor interface 5 (class `FF`, endpoint `04`). The 800 × 480 logical frame is rotated and encoded as 480 × 800. Each frame starts at a USB packet boundary with a 16-byte header.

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

Speaker `GET_RANGE` returns both discrete rates in ascending order. Set the rate with `SET_CUR` in alternate setting 0 before switching to alternate setting 1. While streaming, the speaker only accepts its current rate. Feedback tracks the selected speaker rate. The microphone packet size remains fixed for 32 kHz.

| Request | Setup bytes | Data bytes |
| --- | --- | --- |
| Read default speaker clock | `A1 01 00 01 02 05 04 00` | `80 BB 00 00` |
| Select 44.1 kHz | `21 01 00 01 02 05 04 00` | `44 AC 00 00` |
| Read microphone clock | `A1 01 00 01 02 04 04 00` | `00 7D 00 00` |
| Read microphone mute | `A1 01 00 01 02 12 01 00` | `00` unmuted, `01` muted |
| Mute microphone | `21 01 00 01 02 12 01 00` | `01` |

Older V6 versions share clock `04` at 32 kHz. Plugin application PCM still reaches the Mac at 32 kHz. The Mac's USB playback follows the negotiated device format. Verify macOS enumeration, full duplex, and both speaker rates on the V6 candidate. [Descriptors](../../components/usb_device_uac/tusb_uac/uac_descriptors.h) · [Clock control and receive ring](../../components/usb_device_uac/usb_device_uac.c)

### Microphone mute

Microphone Feature Unit `12` (`02` in a microphone-only build) declares one read-write master mute (channel 0) and no volume. macOS shows it as the `SV Mic` input mute (`kAudioDevicePropertyMute`, input scope, main element). Other selectors, channels and `GET_RANGE` stall.

While muted, the stream keeps running at the same clock and packet size and carries all-zero PCM. Opening and closing the stream keeps the mute. Boot, USB attach and detach, including a bus reset, clear it. Every app that records from `SV Mic` then receives silence. SlashVibe dictation needs nonzero audio within 2 s of starting: a dictation forced onto the device microphone by a Screen key fails with no signal, and any other dictation falls back to the system microphone. Whoever sets the mute must clear it. Read the state with `GET_CUR` or the `mic_muted` field of `SVDBG:HOSTLINK AUDIO_DIAGNOSTICS`.

Older firmware declares no microphone controls, so macOS reports no mute. Changing the declared controls changes the configuration descriptor. macOS rereads it only on enumeration, so a running device needs a replug or reboot after the firmware update.

## RX and TX

The RX UART operates at 1,000,000 baud, 8N1. V6 uses AC710-compatible codecs for RX UART and TX USB. Each version-1 COBS record ends with a zero delimiter. Decoded fields are version and channel u8, nonzero sequence and payload size u16, payload, and CRC32C u32 covering header and payload.

| Channel | P4 ↔ RX UART | P4 ↔ TX USB CDC |
| --- | --- | --- |
| 1 | 4 B control | 4 B maintenance control, including PING |
| 2 | 1–197 B OTA payload | Up to 197 B outbound, up to 13 B status inbound |
| 3 | 4 B battery and status | Battery uses the RX path |
| 4 | 8 B wired pairing | 8 B wired pairing |
| 5 / 6 | — | Debug logs / shipping mode |

RX control carries a version/type byte with one nibble each, a nonzero internal sequence, event ID and event value. Type 1 is control and 2 is status. Battery query is `11 <seq> 00 00` on channel 3. Reports and change events use `12` and `13`, followed by sequence, percentage and status bits. Bit 0 indicates a valid sample. Invalid percentage is `FF`.

P4 asserts DTR/RTS after TX enumeration and requires two valid PING replies. The bridge matches each response to the current request and connection. Verify DATA with `next_offset` and query before retrying an uncertain END. Bridge deadlines are 7 seconds for ordinary requests, 8 for BEGIN and 9 for END. Shipping mode confirms the final result with `SHIP_STATUS` for the original operation. [RX control](../../components/slashvibe_mic_control/README.md) · [TX maintenance](../../components/slashvibe_tx_usb_maintenance/README.md)

The receiver delivers the controller input baseline on connection or source change. Subsequent samples include the full KEY1–KEY4 state and one of five joystick positions. Last-key release and joystick centering count as changes. A steady hold may remain silent. Report source invalidation explicitly. P4 sends no per-input acknowledgment.

## Wire examples

The [Waiting vectors](../../tests/host/waiting_protocol/vectors.json) cover TLVs, snapshot transactions and address 1 payloads. In snapshot 103, task 2 shows multiple-choice question 501, the second of three questions. Field 9 is `09 06 00 01 03 02 00 03 00`, permitting Skip and Open. The KEY2 and KEY3 reports start with `19 04 02 22 00` and `19 04 04 44 00`. The `skip` vector uses operation ID 7 and the `skip_failed` vector carries its rejection. Run `python3 tests/host/waiting_protocol/run.py` from the SDK root to verify digests, deltas, input reports, actions and replies.

| Message | Payload | Full HDLC frame |
| --- | --- | --- |
| Address 1, screen awake | `33 01 01 00 00` | `7e 03 03 33 01 01 00 00 49 78 ef 75 7e` |
| Address 1, dictation turn 42 starts | `2a 01 01 2a 00 00 00` | `7e 03 03 2a 01 01 2a 00 00 00 15 fc 75 03 7e` |
| Address 5, layout query sequence 1 | `01 01 00 01 00 00 00` | `7e 0b 03 01 01 00 01 00 00 00 e4 32 44 3f 7e` |

Update this reference with changes to direction, ID, fields, byte order, length, capability negotiation, error handling or compatibility. Include updated byte examples or executable vectors and verify both ends. Record the actual firmware version, profile and observed result for integration or hardware validation. [Verification entry points](../../tests/README.md)
