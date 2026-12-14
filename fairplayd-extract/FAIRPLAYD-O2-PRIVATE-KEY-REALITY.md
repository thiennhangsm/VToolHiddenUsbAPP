# fairplayd.O2 — private RSA key (what static analysis can and cannot do)

## TL;DR

- **`fairplayd.O2` is not “encrypted” on disk** — there is no `LC_ENCRYPTION_INFO` / `cryptid` slice to decrypt. The Mach-O is plain armv7 code + data.
- The matching **private** key for `CN=fairplayd.3333AF100127AF0003AF000001` is **not** stored as PEM, PKCS#1, PKCS#8, or raw `(p,q,d)` in this file (verified: full-file DER scan, GCD factor hunt, modulus search).
- Apple embeds the key in a **FairPlay white-box RSA** implementation: signing works, but **`d` / CRT primes never appear** as normal integers you can grep or `openssl rsa -in` from the binary.

## What is in the file

| Content | Count / notes |
|--------|----------------|
| X.509 FairPlay certificates | 38 (includes public RSA keys only) |
| `fairplayd.3333…` identity cert | offset ~`0x80a474`, RSA-1024, same as in `playd.H2` |
| `FairPlayKeyData` activation blob | **Not** inside `fairplayd.O2` (lives in activation plists / server tooling) |

Public material already exported: `fairplayd_identity.pem`, `fairplayd_rsa_public.pem`.

## Why “decrypt the .O2” is the wrong model

Decryption applies to **FairPlay-encrypted app binaries** (App Store IPAs, `cryptid=1` Mach-O segments) or **keybags** — not to `fairplayd` itself on a normal filesystem dump. Your copy is already readable (`strings`, embedded certs, disassembly).

The bytes after the fairplayd cert (~`0x80a743`) are **high-entropy data/code**, not a wrapped PKCS#8 key (AES/XOR with cert serial was tried — no ASN.1 private key).

## How researchers actually recover signing keys

1. **Device keychain / activation dump** — private key material for *your* unit (if ever exported) in backup/keychain, not in `/usr/sbin/fairplayd.*`.
2. **Donor `activation_record.plist`** — reuse `FairPlayKeyData`, certs, and tokens from an already-activated donor (see `frpfile_gen.php` in your Telegram folder). That bypasses needing fairplayd’s white-box key on disk.
3. **Bellcore CRT fault attack on `RSASign`** — one correct + one faulty RSA signature → `gcd` → factor `N` → rebuild PEM. Done on **macOS `apsd`** (same white-box family); requires running/hooking the signer, not parsing the binary.
4. **Full white-box reversal** — deobfuscate OLLVM + table-based RSA (months of RE); not a single decrypt step.

## Modulus (for matching keys from other dumps)

```
E3F56EA1EB249A7757F53B5320517D07D644FC0865EA59EB900BBBCB9539CA699B96AA3E1E40A40C5EFAC8C58188E9B13E7ED5BF2BC221F5D4121FDBE40B492A09AB44132506DB9991AE94F13820D12CFD5E2BD531774D83377FCBB19B7C804DD42558A4D2FAB4F99093197C5BA6CF7D688A18F3F156178C6ED8CC52E08CA2CAFD
```

Any PEM you find elsewhere must match this modulus to sign as this fairplayd identity.

## Methods tried (static + online) on `fairplayd.O2` / modulus `E3F5…`

| Method | Source / idea | Result |
|--------|----------------|--------|
| PEM / DER / PKCS#8 grep | Standard key extraction | **No private key** |
| GCD / raw `p`,`q` hunt | Embedded CRT primes | **0 hits** |
| OpenSSL BIGNUM limb scan | 32-bit LE/BE limbs (OpenSSL layout) | **0 factors** |
| PKCS#1 v1.5 sig scan | `pow(s,e,N)` → `00 01 FF… 30 21` | **0** valid sigs in cert region |
| Fermat / Pollard ρ / p−1 | Weak-key factorization | **No split** of `N` |
| FactorDB API | Known global factors | **Unknown** (empty) |
| ECM (`primefac`) | Online-style semiprime attack | **No factors** in practical time |
| AES/XOR unwrap after cert | Encrypted PKCS#8 guess | **No key** |

`N` is a normal 1024-bit semiprime; it is **not** practically factorable offline without a breakthrough.

## Published way to get the private key (FairPlay white-box family)

Security research on Apple **apsd** (same white-box RSA line) documents **Bellcore CRT fault injection**, not static decrypt:

1. Run / emulate the daemon and hook **RSASign**.
2. Capture **one correct** signature and **one faulty** signature (same message `m`).
3. `p = gcd(sig_faulty^e − m, N)` → `q = N/p` → build PEM.

Use: `fairplayd-extract/bellcore_recover_rsa.py` (needs `cryptography`) once you have `m`, `sig_correct`, `sig_faulty`.

White-box **table reversal** (full DE + algebra on lookup tables) is the only other static-adjacent path; it is a large RE project, not a single decrypt of `.O2`.