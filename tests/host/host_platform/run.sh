#!/bin/sh
set -eu
test_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(cd "$test_dir/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
link="$root/components/sv_hostlink"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$link/include" -I"$link/src/session" \
    "$test_dir/host_platform_test.c" -o "$out/test"
"$out/test"
