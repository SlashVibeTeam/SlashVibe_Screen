"""Test the production CTL1 routes, worker, sessions and event scheduling offline."""
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
COMPONENTS = HERE.parents[1]
CONTROL = HERE.parent / "src/control"
RUNTIME = CONTROL / "runtime"

# Stub only the device SDK and task scheduler. The test steps the production
# worker explicitly so it can run without background threads.
HEADERS = {
    "sdkconfig.h": """
#pragma once
#define CONFIG_SLASHVIBE_MIC_AC710_COMPAT 1
#define CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE 1
""",
    "esp_err.h": """
#pragma once
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE,
       ESP_ERR_NOT_FINISHED, ESP_ERR_TIMEOUT, ESP_ERR_NOT_SUPPORTED };
""",
    "esp_attr.h": "#define EXT_RAM_BSS_ATTR",
    "esp_timer.h": "#include <stdint.h>\nint64_t esp_timer_get_time(void);",
    "esp_app_desc.h": """
#pragma once
#include <stdint.h>
typedef struct {
    const char *project_name, *version, *idf_ver;
    uint8_t app_elf_sha256[32];
} esp_app_desc_t;
static inline const esp_app_desc_t *esp_app_get_description(void)
{
    static const esp_app_desc_t app = {
        .project_name = "lvgl_demo_v9", .version = "1.0.0", .idf_ver = "v5.5.4",
    };
    return &app;
}
""",
    "esp_heap_caps.h": """
enum { MALLOC_CAP_INTERNAL = 1, MALLOC_CAP_8BIT = 2, MALLOC_CAP_SPIRAM = 4 };
#define heap_caps_get_free_size(caps) ((void)(caps), (size_t)0)
#define heap_caps_get_largest_free_block(caps) ((void)(caps), (size_t)0)
""",
    "freertos/FreeRTOS.h": """
typedef int portMUX_TYPE, StaticTask_t;
typedef void *TaskHandle_t;
typedef uint32_t StackType_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define taskENTER_CRITICAL(m) ((void)(m))
#define taskEXIT_CRITICAL(m) ((void)(m))
""",
    "freertos/task.h": """
#define xTaskCreateStatic(fn,name,n,arg,prio,stack,storage) ((void)(fn), (void)(stack), (storage))
#define ulTaskNotifyTake(clear,timeout) 0
#define xTaskNotifyGive(task) ((void)(task))
""",
}


def main():
    sources = [
        HERE / "v7_ctl1_test.c", COMPONENTS / "slashvibe_mic_control/sv_ac710_aux.c",
        COMPONENTS / "slashvibe_tx_usb_maintenance/slashvibe_aw_uart_v1.c",
        COMPONENTS / "slashvibe_wire/slashvibe_wire.c",
    ]
    sources.extend(CONTROL / f"{name}.c" for name in ("json", "session", "stream", "discovery",
                                                      "ota_inspect"))
    sources.extend(RUNTIME / f"ctl1_{name}.c" for name in (
        "cdc", "queries", "worker", "tx_commands", "imu_events", "capture", "mic",
        "streaming_session", "settings",
    ))
    includes = [COMPONENTS / name / "include" for name in (
        "sv_hostlink", "sv_hostlink_tasks", "sv_input", "sv_mic", "slashvibe_mic_control",
        "sv_settings", "sv_ota", "sv_usb_hdlc", "bsp", "slashvibe_tx_usb_maintenance",
        "slashvibe_wire",
    )]
    with tempfile.TemporaryDirectory(prefix="v7-ctl1-") as directory:
        temp = Path(directory)
        for name, body in HEADERS.items():
            path = temp / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(body + "\n")
        binary = temp / "ctl1"
        # Inject capabilities without a board ID. Hall support is independent of the board and AUX.
        for board, aux, hall, usb, ac710, wired in (
            (7, 1, 0, 1, 1, 1), (6, 0, 1, 1, 1, 1),
            (6, 0, 1, 0, 0, 0), (6, 0, 1, 1, 0, 1), (7, 1, 0, 1, 1, 0),
            (None, 1, 0, 1, 1, 1), (None, 0, 1, 1, 1, 1), (None, 0, 0, 1, 1, 1),
        ):
            profile = f"real_v{board}_boe_3_97_no_small" if board else "host"
            flags = [f"-DCONFIG_SLASHVIBE_BOARD_REAL_V{board}_BOE_3_97_NO_SMALL=1"] if board else []
            print(f"CTL1 {profile} AUX={aux} Hall={hall} TX USB={usb} AC710={ac710} wired={wired}",
                  flush=True)
            subprocess.run([
                os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                *flags, f'-DTEST_BOARD="{profile}"',
                f"-DCONFIG_SLASHVIBE_MIC_TX_AUX={aux}",
                f"-DCONFIG_SLASHVIBE_TX_HALL={hall}",
                f"-DCONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE={usb}",
                f"-DCONFIG_SLASHVIBE_TX_USB_AC710_COMPAT={ac710}",
                f"-DCONFIG_SLASHVIBE_TX_USB_GPIO26_27_CONFIRMED={wired}",
                "-include", "sdkconfig.h", f"-I{temp}", f"-I{RUNTIME}",
                *(f"-I{p}" for p in includes), *map(str, sources), "-o", str(binary),
            ], cwd=temp, check=True, timeout=60)
            subprocess.run([str(binary)], cwd=temp, check=True, timeout=10)


if __name__ == "__main__":
    main()
