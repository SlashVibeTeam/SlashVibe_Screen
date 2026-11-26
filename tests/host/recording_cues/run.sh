#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
test_dir=tests/host/recording_cues
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir "$out/freertos"
for h in sdkconfig esp_err esp_log esp_attr esp_check freertos/FreeRTOS freertos/semphr freertos/task; do touch "$out/$h.h"; done
cc -std=c11 -Wall -Werror -fsanitize=address,undefined -Icomponents/sv_hostlink/include -Icomponents/sv_hostlink/src/session "$test_dir/state_test.c" -o "$out/state"
"$out/state"
sound=components/sv_sound_feedback
cc -std=c11 -Wall -Werror -fsanitize=address,undefined -include "$test_dir/ports.h" -I"$out" -I"$sound/include" -I"$sound/private" -Icomponents/bsp/include "$test_dir/worker_test.c" "$sound/src/feedback_player.c" "$sound/src/feedback_queue.c" "$sound/src/feedback_policy.c" "$sound/src/builtin_sounds.c" -o "$out/worker"
"$out/worker"
echo 'Recording state and feedback worker checks passed'
