#!/usr/bin/env python3
"""Build SlashVibe Screen firmware from an activated ESP-IDF shell."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
IDF_VERSION = "ESP-IDF v5.5.4"
GENERATED_DIRS = (".build/", "managed_components/", "recovery/managed_components/")


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


def init_git_excludes():
    exclude = ROOT / os.fsdecode(git("rev-parse", "--git-path", "info/exclude").rstrip(b"\r\n"))
    if exclude.is_symlink():
        raise ValueError(f"Local Git exclude file is a symbolic link ({exclude}).")
    existing = exclude.read_bytes() if exclude.exists() else b""
    rules = [f"/{directory}".encode() for directory in GENERATED_DIRS]
    rules.append(b"__pycache__/")
    missing = [rule for rule in rules if rule not in existing.splitlines()]
    if missing:
        exclude.parent.mkdir(parents=True, exist_ok=True)
        exclude.write_bytes(b"\n".join([b"# SlashVibe Screen SDK generated files", *missing, b"", existing]))
    print(f"Generated file exclusions are configured in {exclude}.")


def verify_config(config, recovery):
    if config.is_symlink():
        raise ValueError(f"Build configuration is a symbolic link ({config}).")
    profile = (
        "CONFIG_SLASHVIBE_RECOVERY_BOARD_REAL_V6=y"
        if recovery
        else "CONFIG_SLASHVIBE_BOARD_REAL_V6_BOE_3_97_NO_SMALL=y"
    )
    table = "../partitions.csv" if recovery else "partitions.csv"
    required = {
        profile,
        'CONFIG_IDF_TARGET="esp32p4"',
        'CONFIG_ESPTOOLPY_FLASHSIZE="16MB"',
        "CONFIG_PARTITION_TABLE_CUSTOM=y",
        f'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="{table}"',
    }
    if not required.issubset(config.read_text(encoding="utf-8").splitlines()):
        raise ValueError(f"Build configuration does not match the Screen board and partition layout ({config}).")


def build(args):
    commit = git("rev-parse", "--verify", "HEAD").decode().strip()
    tracked_edits = git("status", "--porcelain", "--untracked-files=no")
    untracked = git("ls-files", "--others", "--exclude-standard", "-z").split(b"\0")
    generated = tuple(directory.encode() for directory in GENERATED_DIRS)
    dirty = bool(tracked_edits or any(path and not path.startswith(generated) for path in untracked))
    dirty_owner = args.dirty_owner.strip() if args.dirty_owner else None
    if dirty and not dirty_owner:
        raise ValueError("Pass --dirty-owner to identify the tracked or untracked source changes in this build.")

    idf_path = os.environ.get("IDF_PATH")
    if not idf_path:
        raise ValueError("Activate the ESP-IDF v5.5.4 environment before building.")
    idf = [sys.executable, str(Path(idf_path).expanduser().resolve() / "tools/idf.py")]
    detected = subprocess.check_output(idf + ["--version"], text=True).strip()
    if detected != IDF_VERSION:
        raise ValueError(f"Expected {IDF_VERSION}. Detected {detected}.")

    project = ROOT / "recovery" if args.recovery else ROOT
    build_root = ROOT / ".build"
    build_dir = build_root / ("idf-v5.5.4-recovery-v6" if args.recovery else "idf-v5.5.4-real-v6")
    config = build_dir / "sdkconfig"
    if any(path.is_symlink() for path in (build_root, build_dir, config)):
        raise ValueError(f"Build paths must be real directories or files ({build_dir}).")
    build_root.mkdir(exist_ok=True)

    identity = {
        "repository": str(ROOT),
        "commit": commit,
        "dirty": dirty,
        "dirty_owner": dirty_owner if dirty else None,
        "hardware_profile": "v6",
        "partition_sha256": hashlib.sha256((ROOT / "partitions.csv").read_bytes()).hexdigest(),
        "idf_version": detected,
        "build_dir": str(build_dir),
        "project": "recovery" if args.recovery else args.app,
        "pid": os.getpid(),
    }
    command = idf + ["-B", str(build_dir), "-D", f"SDKCONFIG={config}", "-D", "SDKCONFIG_DEFAULTS=sdkconfig.defaults"]
    if not args.recovery:
        command += ["-D", f"SV_APP={args.app}", "-D", f"SV_V6_SMOKE={'ON' if args.smoke else 'OFF'}"]

    lock = build_root / f"{build_dir.name}.owner.lock"
    try:
        owner = lock.open("x", encoding="utf-8")
    except FileExistsError:
        raise ValueError(f"Build directory already has an owner ({lock}).") from None
    try:
        with owner:
            plan = json.dumps(identity, indent=2)
            owner.write(plan + "\n")
        print(plan, flush=True)
        if config.exists():
            verify_config(config, args.recovery)
        subprocess.run(command + ["reconfigure"], cwd=project, check=True)
        verify_config(config, args.recovery)
        if not args.configure_only:
            subprocess.run(command + ["build"], cwd=project, check=True)
            print(f"Build output is in {build_dir}.")
    finally:
        lock.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group()
    target.add_argument("--app", default="dashboard", help="application directory under apps/ (default: dashboard)")
    target.add_argument("--recovery", action="store_true", help="build the standalone Recovery project")
    parser.add_argument("--smoke", action="store_true", help="enable the board smoke checks for the application")
    parser.add_argument("--configure-only", action="store_true", help="configure the build without compiling")
    parser.add_argument("--dirty-owner", help="identify the owner of local source changes")
    parser.add_argument("--init-git-excludes", action="store_true", help="configure local Git excludes for generated files and exit")
    args = parser.parse_args()
    if args.recovery and args.smoke:
        parser.error("--smoke applies to application builds")
    try:
        checkout = Path(os.fsdecode(git("rev-parse", "--show-toplevel").rstrip(b"\r\n"))).resolve()
        if checkout != ROOT:
            raise ValueError("Run this tool from a SlashVibe Screen Git checkout.")
        if args.init_git_excludes:
            init_git_excludes()
        else:
            build(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Build setup failed ({error})\n")


if __name__ == "__main__":
    main()
