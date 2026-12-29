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
GENERATED_DIRS = (".build/", "managed_components/")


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


def verify_config(config, board):
    if config.is_symlink():
        raise ValueError(f"Build configuration is a symbolic link ({config}).")
    required = {
        f"CONFIG_SLASHVIBE_BOARD_REAL_{board.upper()}_BOE_3_97_NO_SMALL=y",
        'CONFIG_IDF_TARGET="esp32p4"',
        'CONFIG_ESPTOOLPY_FLASHSIZE="16MB"',
        "CONFIG_PARTITION_TABLE_CUSTOM=y",
        'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"',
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

    build_root = ROOT / ".build"
    build_dir = build_root / f"idf-v5.5.4-real-{args.board}"
    config = build_dir / "sdkconfig"
    if any(path.is_symlink() for path in (build_root, build_dir, config)):
        raise ValueError(f"Build paths must be real directories or files ({build_dir}).")
    build_root.mkdir(exist_ok=True)

    identity = {
        "repository": str(ROOT),
        "commit": commit,
        "dirty": dirty,
        "dirty_owner": dirty_owner if dirty else None,
        "hardware_profile": args.board,
        "partition_sha256": hashlib.sha256((ROOT / "partitions.csv").read_bytes()).hexdigest(),
        "idf_version": detected,
        "build_dir": str(build_dir),
        "project": args.app,
        "pid": os.getpid(),
    }
    defaults = "sdkconfig.defaults"
    if args.board == "v6":
        defaults += ";sdkconfig.defaults.v6"
    command = idf + [
        "-B", str(build_dir), "-D", f"SV_BOARD={args.board}",
        "-D", f"SDKCONFIG={config}", "-D", f"SDKCONFIG_DEFAULTS={defaults}",
    ]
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
            verify_config(config, args.board)
        subprocess.run(command + ["reconfigure"], cwd=ROOT, check=True)
        verify_config(config, args.board)
        if not args.configure_only:
            subprocess.run(command + ["build"], cwd=ROOT, check=True)
            print(f"Build output is in {build_dir}.")
    finally:
        lock.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=("v6", "v7"), default="v7", help="Screen board profile (default: v7)")
    parser.add_argument("--app", default="dashboard", help="application directory under apps/ (default: dashboard)")
    parser.add_argument("--smoke", action="store_true", help="enable the board smoke checks for the application")
    parser.add_argument("--configure-only", action="store_true", help="configure the build without compiling")
    parser.add_argument("--dirty-owner", help="identify the owner of local source changes")
    parser.add_argument("--init-git-excludes", action="store_true", help="configure local Git excludes for generated files and exit")
    args = parser.parse_args()
    if args.smoke and args.board != "v6":
        parser.error("--smoke requires --board v6")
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
