"""Check the production Waiting protocol against wire vectors shared by Screen and Mac."""
import json
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
COMPONENTS = HERE.parents[2] / "components"
LINK = COMPONENTS / "sv_hostlink"
TASKS = COMPONENTS / "sv_hostlink_tasks"


def main():
    vectors = json.loads((HERE / "vectors.json").read_text())
    includes = [
        LINK / "include", LINK / "src/session", TASKS / "include",
        TASKS / "private", COMPONENTS / "sv_input/include",
    ]
    sources = [
        HERE / "waiting_protocol_test.c",
        LINK / "src/control/json.c", LINK / "src/control/discovery.c",
        LINK / "src/session/interaction_queue.c", LINK / "src/input/input_report.c",
        LINK / "src/input/slashvibe_hostlink_interaction_action.c",
        LINK / "src/protocol.c", LINK / "src/slashvibe_utf8.c",
        TASKS / "src/task_state.c", TASKS / "src/task_state_v6.c", TASKS / "src/task_pool.c",
    ]
    with tempfile.TemporaryDirectory(prefix="waiting-protocol-") as temp:
        build = Path(temp)
        with (build / "vectors.h").open("w") as header:
            for name, encoded in vectors.items():
                data = ", ".join(f"0x{value:02x}" for value in bytes.fromhex(encoded))
                header.write(f"static const uint8_t wire_{name}[] = {{{data}}};\n")
        output = build / "waiting_protocol_test"
        subprocess.run([
            "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
            "-I", str(build), *(f"-I{path}" for path in includes),
            *map(str, sources), "-o", str(output),
        ], check=True)
        subprocess.run([str(output)], check=True, timeout=10)


if __name__ == "__main__":
    main()
