#!/usr/bin/env python3
"""
build_firmware.py - Build credential-free release firmware, one binary per LoRa region.

Builds in a temporary project with generic credentials and exports to
Firmware/firmware_<region>_v<version>.bin.

Use flash_board.py instead when you want to flash a specific board with its
real credentials.

Usage:
    python build_firmware.py                 # build all regions (EU US AU AS JP KR IN)
    python build_firmware.py EU US           # build only these regions
    python build_firmware.py --dry-run       # show the plan, build nothing
"""

import argparse
import configparser
import hashlib
import os
from pathlib import Path
import re
import shutil
import tempfile
import subprocess
import sys

import flash_board as fb

ALL_REGIONS = ["EU", "US", "AU", "AS", "JP", "KR", "IN"]

# Generic, credential-free values for the public release firmware.
# Boards receive their real credentials later (via flash_board.py or runtime config).
GENERIC_BOARD = {
    "kit_id": "1000",
    "api_key": "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX",
    "appeui": "0000000000000000",
    "deveui": "0000000000000000",
    "appkey": "00000000000000000000000000000000",
    "mqtt_ip": fb.DEFAULT_MQTT_IP,
}


OUTPUT = fb.ROOT / "Firmware"


def release_plan():
    config = configparser.ConfigParser(interpolation=None)
    config.read(fb.ROOT / "platformio.ini", encoding="utf-8")
    flags = config["env:esp32-s3-devkitc-1"]["build_flags"]
    match = re.search(r'TAC_VERSION="(\d{1,3}\.\d{2})"', flags)
    if not match or int(match[1].split(".")[0]) > 255:
        sys.exit("Invalid TAC_VERSION in platformio.ini")
    version = match[1]
    names = {}
    for region in ALL_REGIONS:
        flags = config["env:" + region]["build_flags"]
        freq = re.search(r'CUSTOM_LORA_FQZ="([A-Z/]+) (\d+) MHz"', flags)
        if not freq or f'TAC_REGION="{region}"' not in flags:
            sys.exit(f"Invalid region flags for {region}")
        label = freq[1].replace("/", "_")
        names[region] = f"firmware_{label}_{freq[2]}_v{version.replace('.', '_')}.bin"
    if len(set(names.values())) != len(names):
        sys.exit("Duplicate release filenames")
    return version, names


def check_binary(path, version, region):
    data = path.read_bytes()
    markers = [f"{version} {region}", GENERIC_BOARD["api_key"], GENERIC_BOARD["appkey"]]
    if not data.startswith(b"\xe9") or any(m.encode() + b"\0" not in data for m in markers):
        sys.exit(f"{path.name}: expected generic ESP32 firmware {version} {region}")
    print(f"{region}: {path.name} ({len(data)} bytes)")
    return hashlib.sha256(data).hexdigest()


def build(project, regions, version, names):
    shutil.copyfile(fb.ROOT / "platformio.ini", project / "platformio.ini")
    for folder in ("include", "src", "lib", "data"):
        shutil.copytree(fb.ROOT / folder, project / folder,
                        ignore=shutil.ignore_patterns("board_credentials.h", "Boards_List*.csv"))
    fb.render_header(GENERIC_BOARD, project / "include" / "board_credentials.h")
    env = os.environ.copy()
    env["PLATFORMIO_BUILD_DIR"] = str(project / ".pio/build")
    env.setdefault("PLATFORMIO_LIBDEPS_DIR", str(fb.ROOT / ".pio/libdeps"))
    for region in regions:
        subprocess.run(["pio", "run", "-e", region], cwd=project, env=env, check=True)
        binary = project / ".pio/build" / region / "firmware.bin"
        check_binary(binary, version, region)
        binary.rename(project / names[region])

    # Publish only after all requested builds have passed.
    OUTPUT.mkdir(exist_ok=True)
    for region in regions:
        (project / names[region]).replace(OUTPUT / names[region])


def main():
    ap = argparse.ArgumentParser(description="Build or verify generic release firmware.")
    ap.add_argument("regions", nargs="*", help="Default: all seven regions")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="Show the plan without writing files")
    mode.add_argument("--verify", action="store_true", help="Check all existing binaries and checksums")
    args = ap.parse_args()
    regions = list(dict.fromkeys(r.upper() for r in args.regions)) or ALL_REGIONS
    if set(regions) - set(ALL_REGIONS) or (args.verify and args.regions):
        ap.error(f"Choose from {ALL_REGIONS} or use --verify without regions")
    version, names = release_plan()
    manifest = OUTPUT / f"SHA256SUMS_v{version.replace('.', '_')}.txt"
    print(f"Firmware {version}: {', '.join(regions)}")
    if args.dry_run:
        for region in regions:
            print(region, names[region])
        return

    if not args.verify:
        work = fb.ROOT / ".pio"
        work.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=work) as tmp:
            build(Path(tmp), regions, version, names)

    if set(regions) != set(ALL_REGIONS):
        print("Partial build. Only a full build updates the checksum file.")
        return

    lines = []
    for region, name in sorted(names.items(), key=lambda item: item[1]):
        if not (OUTPUT / name).is_file():
            sys.exit(f"Missing {name}")
        digest = check_binary(OUTPUT / name, version, region)
        lines.append(f"{digest}  {name}\n")
    checksums = "".join(lines)
    if args.verify:
        if not manifest.exists() or manifest.read_text() != checksums:
            sys.exit(f"Checksum mismatch or missing {manifest.name}")
        print("All checksums verified.")
    else:
        manifest.write_text(checksums, encoding="ascii")
        print(f"Wrote {manifest.name}")


if __name__ == "__main__":
    main()
