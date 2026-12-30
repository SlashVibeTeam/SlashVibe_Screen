#!/bin/sh
set -eu
test_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(cd "$test_dir/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
core="$root/apps/dashboard/components/slashvibe_dashboard_core"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$core/include" -I"$root/components/sv_hostlink/include" \
    -I"$root/components/sv_hostlink_tasks/include" \
    "$test_dir/waiting_focus_test.c" "$core/slashvibe_app_state.c" \
    "$core/slashvibe_dashboard_action.c" "$core/slashvibe_dashboard_state.c" \
    "$core/slashvibe_detail_interaction.c" -o "$out/test"
"$out/test"
