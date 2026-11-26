#!/usr/bin/env python3
"""Use the HDLC of the normal firmware, dispatcher, CDC worker, and BSP to receive code verification for the upgrade."""
import os
from pathlib import Path
import subprocess
import tempfile

test_dir = Path(__file__).resolve().parent
root = test_dir.parents[2]
with tempfile.TemporaryDirectory(prefix="screen-cdc-reconnect-") as temp:
    out = Path(temp)
    # ports.h is injected into the host proxy, while the remaining headers are provided by the actual components.
    for name in ("esp_err.h", "esp_log.h", "freertos/FreeRTOS.h", "freertos/task.h",
                 "class/cdc/cdc_device.h"):
        header = out / "stubs" / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.touch()
    cmd = ["cmake", "-S", str(test_dir), "-B", str(out)]
    pigweed = os.environ.get("SV_PIGWEED_SOURCE")
    cached = root / ".build/idf-v5.5.4-real-v6/_deps/sv_pigweed-src"
    if pigweed or (cached / "pw_hdlc/decoder.cc").is_file():
        cmd.append(f"-DFETCHCONTENT_SOURCE_DIR_SV_PIGWEED={Path(pigweed or cached).resolve()}")
    subprocess.run(cmd, check=True)
    subprocess.run(["cmake", "--build", str(out), "--parallel", "4"], check=True)
    subprocess.run([str(out / "cdc_reconnect")], check=True, timeout=10)
