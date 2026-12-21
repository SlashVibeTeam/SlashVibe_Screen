#!/bin/sh
set -eu

sdk_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$sdk_root"

sh tests/host/dashboard_commands/run.sh
sh tests/host/recording_cues/run.sh
sh tests/host/settings/run.sh
sh tests/host/host_platform/run.sh
sh tests/host/controller_dock/run.sh
sh tests/host/plugin_switcher/run.sh
python3 tests/host/cdc_reconnect/run.py
python3 tests/host/waiting_protocol/run.py
audio_test_dir=$(mktemp -d)
trap 'rm -rf "$audio_test_dir"' EXIT
cc -std=c11 -Wall -Wextra -Werror -I components/usb_device_uac/tusb_uac \
    components/usb_device_uac/tests/speaker_ring_test.c -o "$audio_test_dir/speaker_ring_test"
"$audio_test_dir/speaker_ring_test"
