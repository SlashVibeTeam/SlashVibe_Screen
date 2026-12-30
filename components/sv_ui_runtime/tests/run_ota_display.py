#!/usr/bin/env python3
"""Test the OTA display lifecycle and messages offline with a virtual clock and UI timer."""

import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
UI = HERE.parent


def main():
    with tempfile.TemporaryDirectory(prefix="ota-display-") as directory:
        out = Path(directory)
        # Stub board ports only. Use the production lifecycle, startup and OTA view declarations.
        for name in ("bsp/display", "esp_timer", "esp_err", "esp_lcd_mipi_dsi",
                     "esp_lcd_panel_ops", "freertos/FreeRTOS", "freertos/portmacro", "lvgl"):
            path = out / (name + ".h")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        binary = out / "ota_display"
        subprocess.run([
            os.environ.get("HOST_CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-include", HERE / "ota_display_test_ports.h", f"-I{out}", f"-I{UI / 'include'}",
            HERE / "ota_display_test.c", UI / "src/display/display_lifecycle.c",
            UI / "src/display/display_lifecycle_phase_rules.c",
            UI / "src/system_views/sv_system_ota_presentation.c", "-o", binary,
        ], cwd=out, check=True, timeout=60)
        subprocess.run([binary], cwd=out, check=True, timeout=10)


if __name__ == "__main__":
    main()
