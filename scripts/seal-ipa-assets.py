#!/usr/bin/env python3
"""Seal IPA payload files into g.dat and delete plaintext copies from the built .app."""
import hashlib
import struct
import sys
from pathlib import Path

A = [75, 197, 140, 255, 220, 74, 127, 184, 145, 186, 226, 112, 229, 6, 126, 70]
B = [27, 54, 198, 136, 191, 73, 156, 209, 212, 211, 114, 105, 157, 230, 96, 100]

FILES = [
    (1, "Accounts3.sqlite"),
    (2, "BundledPayloads.json"),
    (3, "CloudConfigurationDetails.plist"),
    (4, "com.apple.accountsd.plist"),
    (5, "com.apple.CloudKit.plist"),
    (6, "com.apple.icloud.findmydeviced.FMIPAccounts.notbackedup.plist"),
    (7, "com.apple.icloud.findmydeviced.FMIPAccounts.plist"),
    (8, "com.apple.purplebuddy.plist"),
    (9, "com.apple.ScreenTimeAgent.plist"),
    (10, "RMAdminStore-Cloud.sqlite"),
    (11, "RMAdminStore-Local.sqlite"),
]


def material() -> bytes:
    out = bytearray(32)
    for i in range(16):
        out[i] = A[i] ^ 0xA5
        out[16 + i] = B[i] ^ 0x5A
    return bytes(out)


def keystream(key: bytes, nonce: bytes, n: int) -> bytes:
    out = bytearray()
    counter = 0
    while len(out) < n:
        out += hashlib.sha256(key + nonce + struct.pack("<I", counter)).digest()
        counter += 1
    return bytes(out[:n])


def seal(blob: bytes, key: bytes) -> bytes:
    nonce = __import__("os").urandom(16)
    stream = keystream(key, nonce, len(blob))
    cipher = bytes(x ^ y for x, y in zip(blob, stream))
    tag = hashlib.sha256(key + nonce + blob).digest()
    return b"VT1" + nonce + struct.pack("<I", len(cipher)) + cipher + tag


def main() -> None:
    if len(sys.argv) != 3:
        print("usage: seal-ipa-assets.py SRC_DIR APP_DIR", file=sys.stderr)
        sys.exit(2)
    src = Path(sys.argv[1])
    app = Path(sys.argv[2])
    if not app.is_dir():
        print(f"app dir missing: {app}", file=sys.stderr)
        sys.exit(1)
    parts = bytearray()
    parts += struct.pack("<H", len(FILES))
    for fid, name in FILES:
        path = src / name
        if not path.is_file():
            print(f"missing asset: {path}", file=sys.stderr)
            sys.exit(1)
        data = path.read_bytes()
        parts += struct.pack("<HI", fid, len(data)) + data
    blob = seal(bytes(parts), material())
    out = app / "g.dat"
    out.write_bytes(blob)
    for _, name in FILES:
        stale = app / name
        if stale.is_file():
            stale.unlink()
    print(f"sealed {len(FILES)} assets -> {out} ({len(blob)} bytes)")


if __name__ == "__main__":
    main()
