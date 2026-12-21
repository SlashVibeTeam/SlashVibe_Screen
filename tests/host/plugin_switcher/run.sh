#!/bin/sh
set -eu
test_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(cd "$test_dir/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
link="$root/components/sv_hostlink"
core="$root/apps/dashboard/components/slashvibe_dashboard_core"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$link/include" -I"$link/src/session" -I"$core/include" \
    "$test_dir/plugin_switcher_test.c" "$link/src/session/plugin_switcher_frame.c" \
    "$link/src/slashvibe_utf8.c" "$core/slashvibe_plugin_switcher.c" -o "$out/test"
"$out/test"
