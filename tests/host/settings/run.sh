#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
out=$(mktemp -d)
trap 'rm -r "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -DSLASHVIBE_HOST_TEST \
    -Itests/host/settings/stubs -Icomponents/sv_settings/include -Icomponents/sv_input/include \
    tests/host/settings/settings_test.c components/sv_settings/src/slashvibe_settings_*.c \
    components/sv_input/src/joystick/joystick_mapping.c -o "$out/test"
"$out/test"
