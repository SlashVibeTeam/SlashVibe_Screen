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

mkdir "$out/freertos"
for header in sdkconfig esp_err esp_log esp_heap_caps esp_app_desc esp_ota_ops esp_system \
              esp_timer freertos/FreeRTOS freertos/semphr freertos/task; do
    touch "$out/$header.h"
done
set -- -I"$out" -I"$link/include" -I"$link/src/session"
for component in sv_usb_hdlc sv_input sv_settings sv_mic slashvibe_mic_control \
                 sv_sound_feedback sv_ota bsp slashvibe_wire slashvibe_tx_usb_maintenance; do
    set -- "$@" -I"$root/components/$component/include"
done
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -include "$test_dir/session_ports.h" "$@" "$test_dir/session_test.c" \
    "$link/src/session/plugin_store.c" "$link/src/session/plugin_switcher_frame.c" \
    "$link/src/session/slashvibe_hostlink_freshness.c" "$link/src/session/interaction_queue.c" \
    "$link/src/input/input_report.c" "$link/src/input/slashvibe_hostlink_navigation.c" \
    "$link/src/input/slashvibe_hostlink_interaction_action.c" \
    "$link/src/input/slashvibe_hostlink_interaction_action_sender.c" \
    "$link/src/protocol.c" "$link/src/slashvibe_utf8.c" -o "$out/session"
"$out/session"
