#!/bin/sh
set -eu
test_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(cd "$test_dir/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CC:-cc}" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pthread \
    -I"$test_dir/stubs" -I"$root/apps/dashboard/include" -I"$root/components/debug/include" \
    -I"$root/apps/dashboard/components/slashvibe_dashboard_core/include" \
    -I"$root/components/sv_hostlink/include" -I"$root/components/sv_hostlink_tasks/include" \
    "$test_dir/runtime_test.c" "$root/components/debug/src/commands/common/slashvibe_command_parse.c" \
    "$root/apps/dashboard/commands/slashvibe_input_command_runtime.c" \
    -o "$out/test"
"$out/test"

commands="$root/apps/dashboard/commands"
set --
for part in dispatch dispatch_action dispatch_value input ops request help help_text output status status_line task \
            page page_value focus focus_value detail detail_value scroll scroll_value; do
    set -- "$@" "$commands/slashvibe_dashboard_command_${part}.c"
done
"${CC:-cc}" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pthread \
    -I"$test_dir/stubs" -I"$root/apps/dashboard/include" -I"$root/components/debug/include" \
    -I"$root/apps/dashboard/components/slashvibe_dashboard_core/include" -I"$root/components/sv_input/include" \
    -I"$root/components/sv_hostlink/include" -I"$root/components/sv_hostlink_tasks/include" \
    "$test_dir/query_test.c" "$root/components/debug/src/commands/common/slashvibe_command_parse.c" \
    "$root/components/debug/src/commands/router/slashvibe_debug_command_output.c" \
    "$root/components/sv_hostlink/src/slashvibe_hostlink_types.c" \
    "$root/apps/dashboard/components/slashvibe_dashboard_core/slashvibe_app_state_names.c" \
    "$commands/slashvibe_debug_command_ui.c" "$commands/slashvibe_input_command_runtime.c" \
    "$commands/slashvibe_ui_command.c" "$commands/slashvibe_ui_command_input.c" \
    "$commands/slashvibe_ui_command_dashboard.c" "$commands/slashvibe_dashboard_command.c" "$@" -o "$out/query"
"$out/query"
