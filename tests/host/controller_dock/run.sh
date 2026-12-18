#!/bin/sh
set -eu
test_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(cd "$test_dir/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
link="$root/components/sv_hostlink"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$test_dir/stubs" -I"$link/include" -I"$root/components/bsp/include" \
    -I"$root/components/bsp/private" -I"$root/components/slashvibe_tx_usb_maintenance/include" \
    "$test_dir/dock_test.c" "$link/src/control/runtime/ctl1_dock.c" "$link/src/control/stream.c" \
    "$link/src/control/session.c" "$link/src/control/json.c" "$link/src/control/discovery.c" \
    -o "$out/test"
"$out/test"
