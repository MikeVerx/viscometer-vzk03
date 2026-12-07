#!/usr/bin/env python3
"""Stage a VZK03 application candidate; never write into the OTA website."""

import argparse
import csv
import hashlib
from pathlib import Path

SKETCH = Path(__file__).resolve().parents[1] / "firmware/vzk03-3.3.0/viscometer"
ARTIFACT_NAME = "vzk03-3.3.0-tmc2209-esp32-dev.bin"
# The application descriptor starts after the 24-byte image header and 8-byte
# first segment header. Its magic is ESP_APP_DESC_MAGIC_WORD (little endian).
APP_DESC_MAGIC = bytes.fromhex("3254cdab")


def ota_capacity(partitions: Path) -> int:
    with partitions.open(newline="", encoding="utf-8") as source:
        rows = [row for row in csv.reader(source) if row and not row[0].startswith("#")]
    slots = {subtype: int(size, 0) for _, kind, subtype, _, size, _ in rows if kind == "app"}
    if not {"ota_0", "ota_1"} <= slots.keys():
        raise ValueError("Both OTA application slots must be present")
    return min(slots["ota_0"], slots["ota_1"])


def stage(image: Path, destination: Path) -> None:
    if image.name != "viscometer.ino.bin":
        raise ValueError("Provide the original application binary, not a merged image")
    data = image.read_bytes()
    if data[:1] != b"\xe9" or data[32:36] != APP_DESC_MAGIC:
        raise ValueError("Not an ESP32 application image")
    capacity = ota_capacity(SKETCH / "partitions.csv")
    if len(data) > capacity:
        raise ValueError(f"Image exceeds an OTA slot: {len(data)} > {capacity} bytes")
    destination.mkdir(parents=True, exist_ok=True)
    (destination / ARTIFACT_NAME).write_bytes(data)
    sha256 = hashlib.sha256(data).hexdigest()
    (destination / "SHA256SUMS").write_text(f"{sha256}  {ARTIFACT_NAME}\n", encoding="ascii")
    print(f"{ARTIFACT_NAME}: {len(data)} / {capacity} bytes; candidate, not an OTA release")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        stage(args.image, args.destination)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
