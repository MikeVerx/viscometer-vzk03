#!/usr/bin/env python3
"""Package a compiled VZK03 4 MB installation and verify its flash layout."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import struct
import zipfile

from provision_ota_key import VARIABLE, validate


SOURCE = Path(__file__).resolve().parent
ROOT = SOURCE.parents[1]
FLASH_ARGUMENTS = (
    "write-flash --flash-mode dio --flash-size 4MB 0x1000 bootloader.bin "
    "0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 application.bin"
)
LAYOUT = {
    (1, 2): (0x9000, 0x5000),
    (1, 0): (0xE000, 0x2000),
    (0, 16): (0x10000, 0x1F0000),
    (0, 17): (0x200000, 0x1F0000),
    (1, 3): (0x3F0000, 0x10000),
}


def check_layout(table: bytes) -> None:
    actual = {}
    for offset in range(0, len(table) - 31, 32):
        magic, kind, subtype, start, size, _, _ = struct.unpack_from("<HBBII16sI", table, offset)
        if magic != 0x50AA:
            break
        actual[kind, subtype] = (start, size)
    if actual != LAYOUT:
        raise ValueError("partition table differs from the VZK03 4 MB NVS and OTA layout")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", required=True, choices=("bench", "release"))
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--boot-app0", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        archive = {
            "application.bin": (args.build / "viscometer.ino.bin").read_bytes(),
            "bootloader.bin": (args.build / "viscometer.ino.bootloader.bin").read_bytes(),
            "partitions.bin": (args.build / "viscometer.ino.partitions.bin").read_bytes(),
            "boot_app0.bin": args.boot_app0.read_bytes(),
            "USB_INSTALL_RU.md": (SOURCE / "USB_INSTALL_RU.md").read_bytes(),
            "Sign-Vzk03Manifest.ps1": (SOURCE / "Sign-Vzk03Manifest.ps1").read_bytes(),
            "BUILD_MODE.txt": (args.mode + "\n").encode(),
        }
        for name in ("index.html", "manifest.webmanifest", "icon.svg", "sw.js"):
            archive[f"web/{name}"] = (ROOT / "docs" / name).read_bytes()
        app = archive["application.bin"]
        check_layout(archive["partitions.bin"])
        if not (65536 <= len(app) <= 0x1F0000 and app[0] == 0xE9):
            raise ValueError("invalid ESP32 application or image does not fit both slots")
        if not (archive["bootloader.bin"][:1] == b"\xe9" and
                len(archive["bootloader.bin"]) <= 0x7000 and
                len(archive["partitions.bin"]) <= 0x1000 and
                0 < len(archive["boot_app0.bin"]) <= 0x2000):
            raise ValueError("boot files do not fit their USB flash addresses")

        config = (SOURCE / "viscometer/config.h").read_text()
        version = re.search(r'VERSION\[\]\s*=\s*"(3\.\d+\.\d+)-', config)
        hardware = re.search(r'OTA_HARDWARE\[\]\s*=\s*"([a-z0-9-]+)"', config)
        if not version or not hardware:
            raise ValueError("cannot read firmware version and hardware variant")
        if args.mode == "release":
            key = validate(os.environ.get(VARIABLE, ""))
            if key not in app:
                raise ValueError("the provided owner key is missing from the compiled application")
            name = "vzk03-" + version[1] + ".bin"
            archive[name] = app
            archive["manifest.txt"] = (
                f"{version[1]}\n{len(app)}\n{hashlib.sha256(app).hexdigest()}\n{hardware[1]}\n"
            ).encode()
        archive["README.txt"] = (
            f"VZK03 {version[1]} ESP32/TMC2209 4 MB, mode: {args.mode}\n"
            "Hardware checks are pending. Back up flash and export reports before writing.\n"
            "Replace COM10 with your actual serial port. See USB_INSTALL_RU.md.\n"
            f"py -m esptool --chip esp32 --port COM10 --baud 115200 {FLASH_ARGUMENTS}\n"
        ).encode()
        archive["SHA256SUMS.txt"] = "".join(
            f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in archive.items()
        ).encode()
        with zipfile.ZipFile(args.output, "x", zipfile.ZIP_DEFLATED) as output:
            for name, data in archive.items():
                output.writestr(name, data)
        with zipfile.ZipFile(args.output) as output:
            if output.testzip() is not None:
                raise ValueError("ZIP integrity check failed")
        print(f"{args.output}: {len(app)} bytes, SHA-256 {hashlib.sha256(args.output.read_bytes()).hexdigest()}")
    except (OSError, ValueError) as error:
        parser.exit(2, f"USB packaging: {error}\n")


if __name__ == "__main__":
    main()
