#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD_DIR=${SLASHVIBE_MARKDOWN_BUILD_DIR:-$ROOT/.build/markdown-demo}
LVGL_ROOT=${SLASHVIBE_LVGL_SOURCE_ROOT:-$ROOT/managed_components/lvgl__lvgl}
cmake -S "$ROOT/simulator" -B "$BUILD_DIR" -G Ninja \
    -DSLASHVIBE_LVGL_SOURCE_ROOT="$LVGL_ROOT"
cmake --build "$BUILD_DIR" --target slashvibe_screen_simulator -j 8
exec "$BUILD_DIR/slashvibe_screen_simulator" --markdown "$@"
