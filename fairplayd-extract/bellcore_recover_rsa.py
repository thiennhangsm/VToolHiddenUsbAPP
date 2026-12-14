#!/usr/bin/env python3
"""
Bellcore CRT fault attack → RSA private key PEM.

Public research path for Apple FairPlay white-box RSA (apsd/fairplayd family):
  - Obtain one correct PKCS#1 v1.5 signature and one faulty signature for the same message.
  - p = gcd(sig_faulty^e - m, N); then q = N/p; build d and PEM.

fairplayd.O2 does not ship pre-made PEM keys; white-box hides d/p/q. This script
is the standard recovery step **after** runtime fault injection on RSASign.

Requires: pip install cryptography

Example (hex integers):
  python3 bellcore_recover_rsa.py \\
    --n 0xE3F56EA1...CAFD \\
    --m 0x... \\
    --sig-correct 0x... \\
    --sig-faulty 0x...
"""
from __future__ import annotations

import argparse
import math

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.rsa import RSAPrivateNumbers, RSAPublicNumbers

N_DEFAULT = int(
    "E3F56EA1EB249A7757F53B5320517D07D644FC0865EA59EB900BBBCB9539CA699B96AA3E1E40A40C5EFAC8C58188E9B13E7ED5BF2BC221F5D4121FDBE40B492A09AB44132506DB9991AE94F13820D12CFD5E2BD531774D83377FCBB19B7C804DD42558A4D2FAB4F99093197C5BA6CF7D688A18F3F156178C6ED8CC52E08CA2CAFD",
    16,
)


def parse_int(s: str) -> int:
    return int(s.strip(), 0)


def bellcore_factor(n: int, e: int, m: int, sig_faulty: int) -> int:
    g = math.gcd(pow(sig_faulty, e, n) - m, n)
    if g in (1, n):
        raise ValueError("gcd did not split N — fault signature wrong or message mismatch")
    return g


def recover_pem(p: int, q: int, e: int) -> bytes:
    if p > q:
        p, q = q, p
    n = p * q
    phi = (p - 1) * (q - 1)
    d = pow(e, -1, phi)
    key = RSAPrivateNumbers(
        p=p,
        q=q,
        d=d,
        dmp1=d % (p - 1),
        dmq1=d % (q - 1),
        iqmp=pow(q, -1, p),
        public_numbers=RSAPublicNumbers(e=e, n=n),
    ).private_key()
    return key.private_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PrivateFormat.TraditionalOpenSSL,
        encryption_algorithm=serialization.NoEncryption(),
    )


def main() -> None:
    ap = argparse.ArgumentParser(description="Bellcore recover RSA PEM from faulted signature")
    ap.add_argument("--n", default=hex(N_DEFAULT), help="Modulus (default: fairplayd.3333… public N)")
    ap.add_argument("--e", type=int, default=65537)
    ap.add_argument("--m", required=True, help="Signed message representative (integer)")
    ap.add_argument("--sig-correct", required=True, help="Correct signature (integer)")
    ap.add_argument("--sig-faulty", required=True, help="Faulted CRT signature (integer)")
    args = ap.parse_args()

    n = parse_int(args.n)
    m = parse_int(args.m) % n
    s_ok = parse_int(args.sig_correct) % n
    s_bad = parse_int(args.sig_faulty) % n

    if pow(s_ok, args.e, n) != m:
        raise SystemExit("ERROR: sig-correct does not verify (wrong m, N, or signature)")

    p = bellcore_factor(n, args.e, m, s_bad)
    q = n // p
    pem = recover_pem(p, q, args.e)
    print(pem.decode())


if __name__ == "__main__":
    main()