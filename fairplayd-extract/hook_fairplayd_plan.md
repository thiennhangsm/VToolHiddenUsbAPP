# fairplayd.O2 armv7 — path to private PEM (runtime)

**Full hook plan (cert cluster `0x80a478` / `0x36390`, Frida script):** see [`hook_fairplayd_O2_armv7.md`](hook_fairplayd_O2_armv7.md) and [`hook_fairplayd_armv7.js`](hook_fairplayd_armv7.js).

Static extraction from the Mach-O is exhausted (see `FAIRPLAYD-O2-PRIVATE-KEY-REALITY.md`).  
The remaining approach that **does** yield the real fairplayd leaf key is **Bellcore on RSASign**.

## Targets (armv7 `fairplayd.O2`)

| Item | Value |
|------|--------|
| Identity cert file offset | `0x80a474` |
| Modulus **N** | `E3F56EA1…CAFD` |
| **e** | 65537 |

## Steps

1. **Emulate or run on armv7 hardware** (32-bit iOS userspace, or Corellium / old device with `fairplayd.O2` swapped in for RE only).
2. **Breakpoint on RSA PKCS#1 v1.5 sign** entering white-box (trace from XPC / activation path, or hunt for 1024-bit mod-exp loops on **N**).
3. **Capture** `m` (35-byte SHA1 DigestInfo or padded hash), `sig_ok` (128 bytes).
4. **Fault CRT** on the **q** leg (kanxue/apsd pattern: corrupt 64-byte limb during mod-q reduction), capture `sig_faulty`.
5. **Recover PEM:**
   ```bash
   source .venv/bin/activate
   python bellcore_recover_rsa.py --m 0x... --sig-correct 0x... --sig-faulty 0x... > fairplayd_recovered.pem
   openssl rsa -in fairplayd_recovered.pem -noout -modulus
   ```
   Must match **N** above.

## Tooling on Mac host

- `bellcore_recover_rsa.py` + `cryptography` in `.venv`
- `fairplayd_rsa_public.pem` for verification
- Optional: Ghidra / IDA on `fairplayd.O2` with base `0` load, search constant pool near `0x80a000` for cert table and xref to signing code

## What is *not* after the fairplayd cert

At `0x80a743`: 432 bytes, max byte entropy — **not** AES-unwrapped PKCS#8 with serial-derived keys (tested). Treat as code/rodata, not a wrapped PEM.