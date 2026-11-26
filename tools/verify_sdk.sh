#!/bin/sh
set -eu

sdk_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$sdk_root"

sh tests/host/dashboard_commands/run.sh
sh tests/host/recording_cues/run.sh
sh tests/host/settings/run.sh
python3 tests/host/cdc_reconnect/run.py
python3 tests/host/recovery_rx/run.py
