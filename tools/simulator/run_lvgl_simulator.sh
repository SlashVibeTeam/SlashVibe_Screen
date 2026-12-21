#!/bin/sh

set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
screen_root=$(CDPATH= cd -- "${script_dir}/../.." && pwd)

scenario=multi-task
build_dir=${screen_root}/.build/lvgl-simulator
capture_dir=
capture_once_dir=
capture_motion_reference_dir=
capture_waiting_flow_dir=
capture_voice_beam_dir=
capture_token_roll_dir=
capture_host_focus_dir=
capture_copy_dir=
capture_plugin_switcher_dir=
motion_demo=0
segment1_demo=0
segment1_manual=0
reduced_motion=0
lvgl_root=${SLASHVIBE_LVGL_SOURCE_ROOT:-}

usage() {
    cat <<EOF
Usage: $0 [--scenario empty|list|one-task|multi-task|done|working|loading|working-output|waiting|error|idle|unknown|speaking|onboarding|motion-reference]
          [--build-dir PATH] [--capture-dir PATH] [--capture-once-dir PATH]
          [--capture-motion-reference-dir PATH] [--capture-waiting-flow-dir PATH]
          [--capture-host-focus-dir PATH] [--capture-copy-dir PATH]
          [--capture-plugin-switcher-dir PATH]
          [--capture-token-roll-dir PATH] [--capture-voice-beam-dir PATH] [--lvgl-root PATH]
          [--motion-demo] [--segment1-demo] [--segment1-manual] [--reduced-motion]

The build directory defaults to .build/lvgl-simulator in this SDK checkout.
LVGL source lookup uses --lvgl-root, then SLASHVIBE_LVGL_SOURCE_ROOT, then
matching managed_components/lvgl__lvgl in this checkout, then a download
of the official LVGL 9.4.0 sources.
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --scenario)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            scenario=$2
            shift 2
            ;;
        --build-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            build_dir=$2
            shift 2
            ;;
        --capture-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_dir=$2
            shift 2
            ;;
        --capture-once-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_once_dir=$2
            shift 2
            ;;
        --capture-motion-reference-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_motion_reference_dir=$2
            shift 2
            ;;
        --capture-waiting-flow-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_waiting_flow_dir=$2
            shift 2
            ;;
        --capture-host-focus-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_host_focus_dir=$2
            shift 2
            ;;
        --capture-copy-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_copy_dir=$2
            shift 2
            ;;
        --capture-plugin-switcher-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_plugin_switcher_dir=$2
            shift 2
            ;;
        --capture-token-roll-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_token_roll_dir=$2
            shift 2
            ;;
        --capture-voice-beam-dir)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            capture_voice_beam_dir=$2
            shift 2
            ;;
        --reduced-motion)
            reduced_motion=1
            shift
            ;;
        --segment1-manual)
            segment1_manual=1
            scenario=motion-reference
            shift
            ;;
        --segment1-demo)
            segment1_demo=1
            scenario=motion-reference
            shift
            ;;
        --motion-demo)
            motion_demo=1
            scenario=motion-reference
            shift
            ;;
        --lvgl-root)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            lvgl_root=$2
            shift 2
            ;;
        -h|--help)
            usage >&1
            exit 0
            ;;
        *)
            usage
            exit 2
            ;;
    esac
done

capture_mode_count=0
[ -n "$capture_voice_beam_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_once_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_motion_reference_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_waiting_flow_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_token_roll_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_host_focus_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_copy_dir" ] && capture_mode_count=$((capture_mode_count + 1))
[ -n "$capture_plugin_switcher_dir" ] && capture_mode_count=$((capture_mode_count + 1))
if { [ "$segment1_manual" = 1 ] && { [ "$capture_mode_count" -gt 0 ] || [ "$motion_demo" = 1 ] || [ "$segment1_demo" = 1 ]; }; } ||
   { [ "$segment1_demo" = 1 ] && { [ "$capture_mode_count" -gt 0 ] || [ "$motion_demo" = 1 ]; }; } ||
   [ "$capture_mode_count" -gt 1 ] ||
   { [ "$motion_demo" = 1 ] && [ "$capture_mode_count" -gt 0 ]; }; then
    usage >&2
    exit 2
fi

case "$scenario" in
    empty|list|one-task|multi-task|done|working|loading|working-output|waiting|error|idle|unknown|speaking|onboarding|motion-reference) ;;
    *)
        usage >&2
        exit 2
        ;;
esac

cmake -S "${screen_root}/simulator" -B "$build_dir" -G Ninja \
    "-DSLASHVIBE_LVGL_SOURCE_ROOT=${lvgl_root}"
cmake --build "$build_dir"

set --
if [ "$reduced_motion" = 1 ]; then set -- --reduced-motion; fi

if [ "$segment1_manual" = 1 ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" --segment1-manual
elif [ "$segment1_demo" = 1 ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" --segment1-demo
elif [ "$motion_demo" = 1 ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" --motion-demo
elif [ -n "$capture_voice_beam_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" --capture-voice-beam-dir "$capture_voice_beam_dir"
elif [ -n "$capture_waiting_flow_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --capture-waiting-flow-dir "$capture_waiting_flow_dir"
elif [ -n "$capture_host_focus_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --capture-host-focus-dir "$capture_host_focus_dir"
elif [ -n "$capture_copy_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --capture-copy-dir "$capture_copy_dir"
elif [ -n "$capture_plugin_switcher_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --capture-plugin-switcher-dir "$capture_plugin_switcher_dir"
elif [ -n "$capture_token_roll_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --capture-token-roll-dir "$capture_token_roll_dir"
elif [ -n "$capture_motion_reference_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --scenario motion-reference \
        --capture-motion-reference-dir "$capture_motion_reference_dir"
elif [ -n "$capture_once_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --scenario "$scenario" --capture-once-dir "$capture_once_dir"
elif [ -n "$capture_dir" ]; then
    exec "${build_dir}/slashvibe_screen_simulator" "$@" \
        --scenario "$scenario" --capture-dir "$capture_dir"
else
    exec "${build_dir}/slashvibe_screen_simulator" "$@" --scenario "$scenario"
fi
