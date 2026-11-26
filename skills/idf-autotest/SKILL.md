---
name: idf-autotest
description: Build ESP32-P4 Screen firmware, choose a flashing workflow, and troubleshoot serial logs while verifying the source commit and worktree.
---

# Screen firmware builds and serial debugging

## Verify the checkout

From the Screen SDK root, run `git status --short --branch` and `git rev-parse HEAD` before building or debugging. Routine builds review Git state. Handle branches, commits, and pushes as separate Git tasks. Preserve changes of unknown ownership. [Repository instructions](../../AGENTS.md)

Fast-forward local `main` to upstream and integrate updates into `dev/main`. Develop each feature on `feat/<name>` from `dev/main` and merge it back when complete. Use a personal fork for PRs and keep each PR focused on one independently verifiable change. [Git workflow](../../docs/development/git_workflow.md) / [Separate worktrees](../../docs/development/git_workflow.md#separate-worktrees)

## Build and inspect serial output

Confirm the hardware using the repository instructions. Point `IDF_PATH` to the local ESP-IDF v5.5.4 installation, activate it, and verify the version.

```sh
. "$IDF_PATH/export.sh"
idf.py --version
```

**Build.** Use the SDK firmware build command, which loads `sdkconfig.defaults`. Release and factory builds require the local maintainer toolset. [SDK build](../../README.md#3-build-the-firmware) / [Factory build](../../docs/development/factory_flash_recovery.md#build)

**Choose the installation workflow.** Use Mac app-owned OTA to update a running Screen. Use the SDK guide for a blank board and the maintainer workflow for factory recovery of an existing device. [Screen OTA](../../docs/development/ota.md) / [Blank-board flashing](../../tools/firmware/flash_blank_board.md) / [Factory maintenance](../../docs/development/factory_flash_recovery.md)

**View logs.** In the activated ESP-IDF shell, enumerate serial ports and match the target by USB identity and serial number.

```sh
python -m serial.tools.list_ports -v
```

Set `PORT` to the matched port. Before opening product CDC, release it from the Mac app and serial tools. Monitor from the build directory that matches the installed firmware. Exit the interactive monitor with `Ctrl+]`.

```sh
idf.py -p "$PORT" monitor
```

**Resolve port contention.** Use `lsof "$PORT"` to identify the owner. On macOS, matching `/dev/cu.*` and `/dev/tty.*` suffixes can refer to the same device, so check both names. If the owner is a leftover `idf.py monitor` or `esp_idf_monitor`, close it from its terminal. If that terminal is gone, terminate only the verified owner and retry.

Record the executed steps, source commit, and worktree state. For hardware work, include the board profile, port, installation result, and relevant logs.
