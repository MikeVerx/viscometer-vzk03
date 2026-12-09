#!/usr/bin/env python3
"""Exercise an in-memory temporary signer against the firmware manifest parser."""

import base64
import hashlib
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parent


def run(*args, **kwargs):
    return subprocess.run(args, check=True, capture_output=True, **kwargs).stdout


def main():
    with TemporaryDirectory() as tmp:
        scratch = Path(tmp)
        header = scratch / 'ota_release_public_key.h'
        provision = ('python3', ROOT / 'provision_ota_key.py', '--mode', 'release', '--header', header)
        private = run('openssl', 'genpkey', '-algorithm', 'EC', '-pkeyopt', 'ec_paramgen_curve:P-256')
        der = run('openssl', 'pkey', '-pubout', '-outform', 'DER', input=private)
        encoded = base64.b64encode(der).decode()
        off_curve = base64.b64encode(der[:27] + bytes(64)).decode()
        for invalid in ('', 'invalid!', off_curve):
            failed = subprocess.run(provision, capture_output=True,
                                    env=dict(os.environ, VZK03_OTA_PUBLIC_KEY_DER_B64=invalid))
            assert failed.returncode == 2 and not header.exists(), failed.stderr
        run(*provision, env=dict(os.environ, VZK03_OTA_PUBLIC_KEY_DER_B64=encoded))
        assert header.exists()

        image = scratch / 'vzk03-3.3.10.bin'
        image.write_bytes(bytes(65536))
        digest = hashlib.sha256(image.read_bytes()).hexdigest()
        manifest = scratch / 'manifest.txt'
        manifest.write_bytes(f'3.3.10\n65536\n{digest}\nvzk03-esp32-tmc2209-4m\n'.encode())
        signature = scratch / 'manifest.sig'
        signature.write_bytes(run('openssl', 'dgst', '-sha256', '-sign', '/dev/stdin', manifest,
                                  input=private))
        del private
        public = scratch / 'public.der'
        public.write_bytes(der)
        probe = scratch / 'verify'
        run('g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
            ROOT / 'ota_manifest_host_test.cpp', '-lcrypto', '-o', probe)
        run(probe, public, manifest, signature, image)
    print('OTA release: key validation, valid signature and tampering rejection passed.')


if __name__ == '__main__':
    main()
