# Markdown text rendering

## Current component interface

`markdown_fonts.h` provides `sv_md_latin_fonts()`, returning the default Latin font list that the return component comes with.
Create a main text view using `sv_md_view_create(parent, sv_md_latin_fonts())`.
When a device font library or other typesetting is required, the caller constructs `sv_md_fonts_t` and passes it in. The font object is held by the caller until the view is destroyed.
All view calls are executed on LVGL/UI owner.

The official Dashboard is paired with `apps/dashboard/markdown/fonts.c`, and is actively passed to the renderer by the application.
The text library in the system is provided by `sv_ui_runtime`. Other applications can directly use the system's font interface or their own font resources.
The public interfaces of the components are implemented by themselves, and the runtime depends on LVGL and the heap.

The component is selected in Kconfig under the labels of Label, Flex, Span, and Symbol Fonts.
`components/esp_lvgl_adapter/cmake/lvgl_text_compat.cmake` Generate compatible source code in their respective build directories, and correct the background of the code within the Markdown entry.
The system UI and Markdown are integrated together in the same Unicode blank character correction, as needed.

Preview the current renderer with the [Markdown demo launcher](../../tools/simulator/run_markdown_demo.sh).

## Historical baseline and access range

For the text in the details page, use MD4C parsing and LVGL Spangroup rendering.
Implement the page and business logic based on the main `8255efe`; first perform text rendering, and then handle the extended long-text transmission and PSRAM caching according to user confirmation.

- Retain the title bar of "main", status/duration, prompt, step list, Loading/Waiting, History, recording, input, and page animations.
- Only transfer the content of the original body label on the main details page to MD4C＋LVGL Spangroup.
- The starting point, width, and minimum content height of the main text should be preserved; the long text will only expand the scroll height, without creating a separate scroll area.
- The cached original body text of "main" will be retained. In case of parsing or resource failure, it will be rolled back to the original plain-text Label of "main".
- Remove the compact layout of the old demo. `--compact` is only a compatibility parameter for the old launcher, and the layout will not change.
- The main task business, USB owner, audio, partitions, Recovery, and OTA processes should be preserved. The extended text is supported through compatibility bits, as described in the 0.3.26 notes.

## Fonts and styles

Latin headings use Geist SemiBold 36 px, SemiBold 32 px, and Medium 30 px.
Body text uses Geist Light 30 px, bold uses SemiBold 30 px, code uses Geist
Mono 26 px, and list symbols use Space Grotesk Regular 30 px.
The Dashboard loads CJK glyphs from the system UI resource package. The three
heading levels use 32, 26, and 24 px. Body text, code, and emphasis use 24 px.
In the emphasis, Latin characters are rendered with greater weight, while Chinese characters follow the conventional font style of the system.
The English text within the Chinese block follows the original font style of the device. If the code contains Chinese characters, use a proportional font; uniform font size is not guaranteed.
English is the original arrow; the existing Chinese-language chain has the symbol font replacement.

The text is in white `#FFFFFF`, links, list symbols, and citation lines are `#72FF47`, and links are underlined.
The spacing between paragraphs is 18 px. For English text, use the AUTO font size; for Chinese text, use a font size that is 170% of the line height, with code blocks having a size of 150%.
The character spacing is rounded to the nearest integer value of LVGL pixels. The code background is `#111111`, and the border is `#2B2B2B`.
For an ordered list, the numbering column is uniformly sized, and the numbers do not break the line. Links in the title do not cover the font size of the title.

The device and simulator share the Latin font subsets and the system UI glyph pack.
Firmware loads the pack from the matching `ui_assets_0` or `ui_assets_1` partition.
The simulator embeds the same pack. [Latin font sources and licenses](fonts/README.md)

## Memory and rendering boundaries

MD4C has a fixed version of 0.5.2; it supports up to 4096 source bytes, 32 content blocks, 128 runs, and 12 levels of nesting.
Only 4 columns/16 rows are allowed in the table. Cells also occupy a certain block of budget. The text size of the device should still follow the main TaskState/wire standard.
The parser does not expand the transmission capacity. The original text is allocated according to its actual length, without reserving complete 4 KiB.

In the ESP documentation and parsing of working memory, the symbol PSRAM is strictly used, with a dynamic total budget of 96 KiB; the LVGL control still uses the main allocator.
Skips the resolution and construction controls in the same original text, and recalculates the height by content/wide/style after it has failed.
Only called by the UI owner; first destroy the borrowed spans, then release the text. If there is a failure, retain the old document, and the page integration will display the original text.

`components/esp_lvgl_adapter/cmake/lvgl_text_compat.cmake` generates the LVGL span source code with inline background drawing in the standalone build directory.
Do not write shared managed_components, and do not reorder text; errors will occur if the source code anchors change during construction, requiring review.
Only the original label "main" and the implementation of column tiles are retained. The rendering patch from the old branch has not been reintroduced.

## Simulator

```sh
tools/simulator/run_markdown_demo.sh --markdown-case english-reference
tools/simulator/run_markdown_demo.sh --markdown-case discount
tools/simulator/run_markdown_demo.sh --markdown-case chinese
tools/simulator/run_markdown_demo.sh --markdown-case discount --plain-reply
```

`--plain-reply` sets the Markdown configuration to empty, used for comparison with the main original text display.
Other examples include mixed, table, typography, explanation, and codex.
The example is the original Markdown string; the full text that exceeds the main text capacity is only previewed through the simulator-only provider.
The device does not have an analog example for the provider.

## Upgrade instructions and verification (2026-09-15)

- The original main test and the Markdown content total 29 items, all of which have passed.
- `markdown_main_parity`: Switch between plain text and Markdown for the same input. Top size: 192 px (excluding scroll bars)
  The title, status/cost time should match the prompt's pixels; the text's pixels should change accordingly; the entire screen should have consistent pixels after returning to the list.
- Overlapping font loading, numbered layout, title links, text reuse, non-duplicable scrolling, and the component's memory is reset to zero after destruction.
- ESP-IDF v5.5.4 / real_v4_boe_3_97_no_small has been compiled successfully. The app size is approximately 2.14 MiB, which is less than the 3 MiB OTA quota.
- Existing partitions will be continued: 512 KiB for the factory is used for Recovery, while the normal app is located in the 3 MiB OTA slot.
  The default factory written to the IDF print output is not a standard application installation solution, and should not be executed directly with the default `idf.py flash`.
- The test image for the same-origin workspace `0.3.25` has been installed in V4 using the Mac App-owned OTA method.
  `running=configured=ota_1`、`state=valid`、`pending_verify=0`。
  Image SHA-256: `b4477e8dbd836aa8352b022b8d6417e2aee8fe0c4cf1c952f116293524ee7ad4`.
- The details of right-clicking, left-clicking, and switching chat entries have been verified in the actual machine. The complete visual and long-term stability acceptance has not yet been completed.
  The above workspace build record does not represent the clean release qualification submitted here.
- No modifications were made to wire, text transmission capacity, or UI resource ABI. The resource slots must have been initialized according to the existing factory process.
  For the test images, use `0.3.25`. To identify the correct image, it is necessary to check the SHA-256 hash, rather than just comparing the version numbers.

The Markdown dump file for the previous 5 MiB old partition layout is a historical demo and is not applicable to the current main baseline.
For actual installation, use the main App-owned OTA／Resource Pairing and Recovery process, and verify the device partition identity.


## 0.3.26 Long body repair

Users in this round have confirmed to extend the Mac/P4 long text link. In V5, the capability bit 9 (0x0200) allows for 4096 UTF-8 bytes.
Only the bit 7 remains at 672, while the remaining bits remain at 224 without any declaration. The bit 8 is reserved for existing audio context capabilities and is not reclaimed.
Decoding, TaskPool, HostLink projection, workspace and text cache are expanded together to avoid further truncation in the intermediate layer.
For V3/V4, continue using 224 bytes. The maximum amount of data that can be reallocated is 256 KiB, as declared through the existing DeviceInfo field.

The above large cache is strictly located within PSRAM: SPIRAM is used for task/transaction allocation, and EXT_RAM_BSS is used for array recombination.
For snapshot read-write slots, working areas, and renderer storage, the internal RAM fallback should be removed.
The plain-text fallback uses PSRAM for the body cache. Markdown spans refer to the parsed document without requiring another copy of the 4 KiB reply.
The handling of LVGL small controls and drawing descriptors is still managed by the framework. PSRAM Returns an error if insufficient, without occupying internal RAM for handling.

For long tables, use the full row width for non-empty headers. Four columns are displayed with widths of 10/20/40/30. The table contains 1214 bytes of data provided by the user.
The actual encoding result of Mac is cross-verified by a P4 decoder, covering the last line, 4 KiB UTF-8, and 4097 bytes of atomic rejection.
Only replies exceeding 4 KiB are subject to the negotiated capacity limit; unlimited length is not guaranteed.

FS has not made any updates. The agreements, compatibility, and test vectors for this round are recorded in the code repositories at both ends, and are not marked as having been synchronized by FS.


0.3.26 Verification results: 31 items Simulator/CMake test passed; P4 4096 bytes boundary, 4097 bytes atomic rejected,
The 1214 bytes actually encoded in Mac has been decoded crossly. The allocation of PSRAM failed, and injecting an internal RAM back is not allowed.
Onboarding stack volume 96 bytes; reorganization arrays and fraction tables are located in 0x4800... external RAM area.
Mac The test target has passed compilation; the XCTest host loading failed, so it is not counted as a successful test. It will be verified independently by the actual framework encoder.
224/672/4096, tail DELTA, voice bit8 compatibility, and 256 KiB handshake negotiation.
The full host entry is still blocked by the old assertion of `input_mapping_test.sh`; this assertion remains unmodified.
The main `8255efe` also failed. Completed protocols, memory, projection, and simulator checks are not affected by this old assertion.

0.3.26 has been approved for App-owned OTA, with both operation/configuration status being ota_0. The health condition is valid, and pending_verify equals 0.
This round's image SHA-256: 94ccdaa48ceebc5323ee3c5694a1b98d9cfe1cd1dd30111f8af4defa41e9be69.
During the installation process, the Mac upper limit for old handshakes was used to block reconnection; after updating the upper limit negotiated by bit9, the original installation reconciliation was completed, and there was no duplicate flushing.
