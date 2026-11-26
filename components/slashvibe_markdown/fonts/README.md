# Markdown Latin font subsets

The SDK ships 2 bpp LVGL glyph tables for ASCII and the additional punctuation
and arrows used by Markdown. Firmware and the simulator use the same tables.
The system UI pack supplies the CJK fallback.

- Geist and Geist Mono use revision `10dc7658f13c38a474cde201bb09a4617267545b`. [Upstream source](https://github.com/vercel/geist-font/tree/10dc7658f13c38a474cde201bb09a4617267545b) · [SIL Open Font License](OFL.txt)
- Space Grotesk uses revision `03507d024a01282884232081fc6011c09ff4e849`. [Upstream source](https://github.com/floriankarsten/space-grotesk/tree/03507d024a01282884232081fc6011c09ff4e849) · [SIL Open Font License](SpaceGrotesk-OFL.txt)

Regeneration requires Python 3, Node.js with `npx`, and network access to the
pinned source files and `lv_font_conv@1.5.3`. The generator verifies the source
SHA-256 hashes in [manifest.json](manifest.json).

```sh
python3 tools/assets/generate_markdown_v2_fonts.py --cache /tmp/markdown-v2-fonts
```
