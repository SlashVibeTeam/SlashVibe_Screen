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
sh tests/host/waiting_focus/run.sh
python3 tests/host/cdc_reconnect/run.py
python3 tests/host/waiting_protocol/run.py
python3 components/sv_mic/tests/run_v7.py
python3 components/sv_hostlink/tests/run_v7_ctl1.py
python3 components/sv_hostlink/tests/run_controller_ota.py
python3 components/sv_ui_runtime/tests/run_ota_display.py
