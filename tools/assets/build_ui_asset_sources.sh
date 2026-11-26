#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
OUTPUT_DIR=${SLASHVIBE_UI_ASSET_SOURCE_DIR:-$ROOT/assets/ui_pack}
FONT_SOURCE=${SLASHVIBE_CJK_FONT_SOURCE:-$ROOT/managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf}
SYMBOL_SOURCE=${SLASHVIBE_SYMBOL_FONT_SOURCE:-$ROOT/managed_components/lvgl__lvgl/scripts/built_in_font/DejaVuSans.ttf}
COMMON_SOURCE="$ROOT/assets/fonts/cjk/glyph_sources/slashvibe_font_noto_sans_cjk_common_24.c"
PROJECT_SOURCE="$ROOT/assets/fonts/cjk/glyph_sources/slashvibe_font_cjk_project_24.c"
CONVERTER=lv_font_conv@1.5.3

[ -f "$FONT_SOURCE" ] || {
    echo "error: Source Han Sans font source not found: $FONT_SOURCE" >&2
    exit 1
}
[ -f "$SYMBOL_SOURCE" ] || {
    echo "error: symbol font source not found: $SYMBOL_SOURCE" >&2
    exit 1
}
if [ -n "${SLASHVIBE_NPX:-}" ]; then
    NPX=$(command -v "$SLASHVIBE_NPX" 2>/dev/null || true)
else
    NPX=$(command -v npx 2>/dev/null || true)
fi
[ -n "$NPX" ] && [ -x "$NPX" ] || {
    echo "error: npx not found; set SLASHVIBE_NPX or put npx on PATH" >&2
    exit 1
}

mkdir -p "$OUTPUT_DIR"
common_symbols=$(LC_ALL=C sed -n '4s/^.*--symbols \(.*\) --size .*$/\1/p' "$COMMON_SOURCE")
project_symbols=$(LC_ALL=C sed -n '4s/^.*--symbols \(.*\) --size .*$/\1/p' "$PROJECT_SOURCE")
[ -n "$common_symbols" ] && [ -n "$project_symbols" ] || {
    echo "error: failed to extract the reviewed CJK glyph sets" >&2
    exit 1
}
symbols=$common_symbols$project_symbols

# Cover Latin-1, extended Latin, Greek letters, Unicode spaces, superscripts,
# subscripts, currencies, units, fractions, arrows, and common technical symbols.
# DejaVu supplies narrow spaces and other glyphs absent from Source Han Sans.
symbol_ranges='0x20-0x7E,0xA0-0x24F,0x370-0x3FF,0x1680,0x2000-0x27BF'
cjk_ranges='0x3000-0x303F,0x3300-0x33FF,0xFF00-0xFFEF'
# Reserve the existing Source Han punctuation used in the old resources to avoid changes in the appearance of punctuation marks between Chinese and English when merging fonts.
# Do not use the entire range of 2000-206F: The text declared after the converter will cover up the previous font.
# Even if the latter does not have the corresponding glyph, it will still cause the thin space/narrow space in DejaVu to be lost again.
cjk_punctuation='  ‐‑‒–—―‖‘’‚“”„†‡•‥…‧‰′″‵‹›※‼⁂⁇⁈⁉⁑'

for size in 16 24 26 32; do
    ranges=$cjk_ranges
    if [ "$size" -eq 16 ]; then ranges=$ranges,0x4E00-0x9FFF; fi
    "$NPX" --yes "$CONVERTER" \
        --font "$FONT_SOURCE" --symbols "$symbols" \
        --range "$ranges" --autohint-off \
        --font "$SYMBOL_SOURCE" --range "$symbol_ranges" --autohint-off \
        --font "$FONT_SOURCE" --symbols "$cjk_punctuation" --autohint-off \
        --size "$size" --bpp 1 --format bin --no-compress --no-kerning \
        -o "$OUTPUT_DIR/cjk${size}.bin"
done

font_sha=$(shasum -a 256 "$FONT_SOURCE" | awk '{ print $1 }')
symbol_sha=$(shasum -a 256 "$SYMBOL_SOURCE" | awk '{ print $1 }')
glyph_sha=$(printf '%s\n' "$symbols" "$symbol_ranges" "$cjk_ranges" \
    'cjk16=0x4E00-0x9FFF' "$cjk_punctuation" | shasum -a 256 | awk '{ print $1 }')
font_bytes=$(wc -c "$OUTPUT_DIR"/cjk16.bin "$OUTPUT_DIR"/cjk24.bin \
    "$OUTPUT_DIR"/cjk26.bin "$OUTPUT_DIR"/cjk32.bin | tail -1 | awk '{ print $1 }')
{
    echo 'SVUI1'
    echo 'schema=1'
    echo 'pack_version=1.1.0'
    echo 'language=zh-Hans'
    echo 'font=SourceHanSansSC-Normal'
    echo 'sizes=16,24,26,32'
    echo "font_bytes=$font_bytes"
    echo "font_source_sha256=$font_sha"
    echo 'symbol_font=DejaVuSans'
    echo "symbol_source_sha256=$symbol_sha"
    echo "symbol_ranges=$symbol_ranges"
    echo "cjk_ranges=$cjk_ranges"
    echo "glyph_set_sha256=$glyph_sha"
    echo 'lv_font_conv=1.5.3'
} > "$OUTPUT_DIR/manifest.txt"

if [ "$font_bytes" -ge $((0x380000 - 0x1000)) ]; then
    echo "error: font payload $font_bytes bytes leaves no pack metadata headroom" >&2
    exit 1
fi

echo "UI font sources: $OUTPUT_DIR"
echo "font payload:    $font_bytes bytes"
echo "slot free:       $((0x380000 - font_bytes)) bytes before pack metadata"
