#!/usr/bin/env python3
"""Validate the owner public key before compiling a BLE-enabled USB image."""

import argparse
import base64
import binascii
import os
from pathlib import Path
import subprocess


VARIABLE = "VZK03_OTA_PUBLIC_KEY_DER_B64"
P256_SPKI_PREFIX = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d03010703420004")


def validate(encoded: str) -> bytes:
    if not encoded:
        raise ValueError(f"release requires {VARIABLE} (Base64 DER SPKI, P-256)")
    try:
        key = base64.b64decode(encoded, validate=True)
    except binascii.Error as error:
        raise ValueError(f"{VARIABLE} must be a single Base64 value") from error
    if (len(key) != 91 or not key.startswith(P256_SPKI_PREFIX)
            or base64.b64encode(key).decode("ascii") != encoded):
        raise ValueError("expected canonical Base64 for a 91-byte uncompressed ECDSA P-256 DER SPKI")
    result = subprocess.run(
        ["openssl", "pkey", "-pubin", "-inform", "DER", "-pubcheck", "-noout"],
        input=key, capture_output=True, check=False,
    )
    if result.returncode != 0:
        raise ValueError("the supplied public point is invalid")
    return key


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", required=True, choices=("bench", "release"))
    parser.add_argument("--header", required=True, type=Path)
    args = parser.parse_args()

    try:
        if args.mode == "bench":
            if args.header.exists():
                raise ValueError("bench build found an existing OTA key header; use a clean source directory")
            print("Bench build: signed BLE OTA disabled.")
            return
        key = validate(os.environ.get(VARIABLE, ""))
        values = ",".join(map(str, key))
        with args.header.open("x", encoding="ascii", newline="\n") as header:
            header.write(f"#pragma once\nconstexpr uint8_t OTA_RELEASE_PUBLIC_KEY[]={{{values}}};\n")
        print("Release key validated: ECDSA P-256 DER SPKI.")
    except (ValueError, OSError) as error:
        parser.exit(2, f"BLE OTA provisioning: {error}\n")


if __name__ == "__main__":
    main()
