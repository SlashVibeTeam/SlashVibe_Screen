#!/usr/bin/env python3
"""Reconnect, overflow, and polling boundaries are verified through the real Recovery queue and protocol distribution."""
import os
from pathlib import Path
import subprocess
import tempfile

test_dir = Path(__file__).resolve().parent
root = test_dir.parents[2]
with tempfile.TemporaryDirectory(prefix="screen-recovery-rx-") as tmp:
    out = Path(tmp)
    # The ports.h that is mandatory provides for ESP/FreeRTOS calls under the host. The rest are represented by the actual component headers.
    (out / "freertos").mkdir()
    for header in ("esp_err.h", "esp_check.h", "esp_log.h", "esp_system.h",
                   "freertos/FreeRTOS.h", "freertos/task.h"):
        (out / header).touch()
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-include", str(test_dir / "ports.h"), f"-I{out}", "-Irecovery/main",
        "-Icomponents/bsp/include", "-Icomponents/sv_hostlink/include",
        "-Icomponents/sv_ota/include", "-Icomponents/sv_usb_hdlc/include",
        str(test_dir / "rx_test.c"), "recovery/main/recovery_usb.c",
        "recovery/main/recovery_protocol.c", "components/sv_hostlink/src/protocol.c",
        "components/sv_hostlink/src/maintenance/maintenance_frame.c",
        "-o", str(out / "test"),
    ], cwd=root, check=True)
    subprocess.run([str(out / "test")], check=True, timeout=15)
