#!/usr/bin/env python3
"""Check TX and RX OTA bridges and display events with a virtual clock and in-memory ports."""

import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
COMPONENTS = HERE.parents[1]
MAINTENANCE = HERE.parent / "src/maintenance"


def main():
    sources = [
        HERE / "controller_ota_test.c", HERE.parent / "src/protocol.c",
        MAINTENANCE / "maintenance_frame.c", MAINTENANCE / "bridge_reply.c",
        MAINTENANCE / "endpoints/slashvibe_tx_usb_ota_bridge.c",
        MAINTENANCE / "endpoints/slashvibe_rx_uart_ota_bridge.c",
    ]
    includes = [COMPONENTS / name / "include" for name in (
        "sv_hostlink", "sv_usb_hdlc", "sv_mic", "sv_ota", "bsp", "slashvibe_tx_usb_maintenance",
    )]
    with tempfile.TemporaryDirectory(prefix="controller-ota-") as tmp:
        out = Path(tmp)
        (out / "freertos").mkdir()
        (out / "freertos/FreeRTOS.h").touch()
        (out / "freertos/portmacro.h").write_text("""
#include <assert.h>
typedef unsigned portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) assert((*(lock))++ == 0)
#define portEXIT_CRITICAL(lock) assert(--(*(lock)) == 0)
""")
        (out / "esp_err.h").write_text("""#pragma once
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_SIZE,
       ESP_ERR_INVALID_ARG, ESP_ERR_TIMEOUT };
""")
        (out / "esp_log.h").write_text("#define ESP_LOGW(...) ((void)0)\n")
        (out / "esp_timer.h").write_text("#include <stdint.h>\nint64_t esp_timer_get_time(void);\n")
        binary = out / "controller_ota"
        subprocess.run([
            os.environ.get("HOST_CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"-I{out}",
            *(f"-I{path}" for path in includes), *sources, "-o", binary,
        ], cwd=out, check=True, timeout=60)
        subprocess.run([binary], cwd=out, check=True, timeout=10)


if __name__ == "__main__":
    main()
