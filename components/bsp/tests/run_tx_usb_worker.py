#!/usr/bin/env python3
"""Exercise the TX USB worker, session and codec with a virtual clock and no USB driver."""

import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BSP = HERE.parent
TX = BSP.parent / "slashvibe_tx_usb_maintenance"
WIRE = BSP.parent / "slashvibe_wire"


def main():
    with tempfile.TemporaryDirectory(prefix="tx-usb-worker-") as tmp:
        out = Path(tmp)
        # Only platform headers use stubs. Compile the production protocol and session directly.
        for name in ("sdkconfig", "esp_bit_defs", "esp_attr", "esp_heap_caps", "esp_intr_alloc",
                     "esp_log", "esp_timer", "freertos/FreeRTOS", "freertos/queue",
                     "freertos/stream_buffer", "freertos/task", "usb/cdc_acm_host", "usb/usb_host"):
            header = out / (name + ".h")
            header.parent.mkdir(exist_ok=True)
            header.touch()
        for board in (6, 7):
            binary = out / f"tx_usb_v{board}"
            subprocess.run([
                os.environ.get("HOST_CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                f"-DCONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL={int(board == 7)}",
                f"-DCONFIG_SLASHVIBE_TX_HALL={int(board == 6)}",
                f"-DCONFIG_SLASHVIBE_TX_USB_SHIPPING={int(board == 6)}",
                f"-I{out}", f"-I{BSP / 'include'}", f"-I{BSP / 'private'}",
                f"-I{BSP / 'src/mic_tx_usb'}",
                f"-I{TX / 'include'}", f"-I{WIRE / 'include'}",
                f"-I{BSP.parents[1] / 'tests/host/dashboard_commands/stubs'}",
                HERE / "tx_usb_worker_test.c", TX / "slashvibe_tx_usb_session.c",
                TX / "slashvibe_aw_uart_v1.c", WIRE / "slashvibe_wire.c", "-o", binary,
            ], cwd=out, check=True, timeout=60)
            subprocess.run([binary], cwd=out, check=True, timeout=10)
            subprocess.run([binary, "--backoff"], cwd=out, check=True, timeout=10)
            subprocess.run([binary, "--control"], cwd=out, check=True, timeout=10)
            subprocess.run([binary, "--dock"], cwd=out, check=True, timeout=10)


if __name__ == "__main__":
    main()
