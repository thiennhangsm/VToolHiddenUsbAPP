# mobileactivationd — traced key path (armv7)

Binary: `mobileactivationd` (MobileActivation **96.60.1**, Aug 2016)

## End-to-end trace (where the private key actually is)

```
create_activation_info / FairPlay sign
  └─ sub_b888  @ 0xb888
        ├─ bl 0x9800  @ 0xbade   … load_identity wrapper
        │     └─ sub_9800 @ 0x9800
        │           └─ bl sub_94e0  … SecItemCopyMatching + SecKey refs
        ├─ bl sub_c580 @ 0xbb24  … sign (PKCS1 / raw RSA over activation blob)
        └─ bl sub_70a8  … logging on failure

generate new activation RSA (1024-bit)
  └─ sub_* @ 0x11a34  (objc helper)
        └─ bl sub_a410 @ 0x11b10   … SecKeyGeneratePair

persist / query keychain
  └─ sub_a80c  … SecItemCopyMatching (generic query builder)
  └─ store_identity / load_identity (strings @ 0xc46ff / 0xc468d)
        └─ com.apple.lockdown.identity.activation
```

**Private key material:** created in **Secure Enclave / Keychain** via `SecKeyGeneratePair`, referenced as **`SecKeyRef`**.  
It is **not** stored as PEM inside `mobileactivationd`, `fairplayd.O2`, or a normal activation plist.

---

## Function map (your IDA names)

| Address | Role |
|---------|------|
| **0x94e0** | `sub_94e0` — fetch existing **public + private** `SecKeyRef` from keychain query (`sub_1b450` → `SecItemCopyMatching`). Single caller: **0x9812** inside `sub_9800`. |
| **0x9800** | **`load_identity` wrapper** — `sub_94e0(0,0, sp, 0)`; returns persistent ref on stack. Called from **`sub_b888`** @ **0xbade** only. |
| **0xa410** | `sub_a410` — **`SecKeyGeneratePair`**, **1024-bit** (`movs r0, #0x400` @ 0x11b0c). Caller: **0x11b10** in **0x11a34**. |
| **0xb888** | `sub_b888` — activation / **FairPlay signature** pipeline; loads identity then **`sub_c580`** sign. Callers: **0x13c3a**, **0x1466e**, **0x1559c**. |
| **0xc580** | `sub_c580` — **crypto sign** (sets up padding/digest buffers, calls stub **0x117eac** / **0x117f40**; uses **`sub_186b0`** for CF/Data). Invoked from `sub_b888` @ **0xbb24**. |
| **0x1b450** | Builds **keychain query** dictionary for identities. |
| **0xa80c** | **`SecItemCopyMatching`** helper (stubs @ 0x117e3c, 0x117e50). |
| **0x186b0** | CFType → NSString / data helper (used heavily on cert and key paths). |
| **0x70a8** | Error/log helper (`failed to …` with file/line). |

---

## Security.framework (your copy)

- Folder is **incomplete** (no `Security` binary).
- **`CloudKeychainProxy`** links the **system** `Security.framework` on device.
- All real `SecKey*` / `SecItem*` execution happens **on the phone**, not from these static files.

---

## `_activation_records.zip` (checked)

Contains **ActivationRecord** plist with:

- `AccountTokenCertificate`, `DeviceCertificate`, `UniqueDeviceCertificate` — **certs only**
- `FairPlayKeyData` — **`BEGIN CONTAINER`** (Apple blob), **not** `BEGIN RSA PRIVATE KEY`
- `AccountTokenSignature` — **128-byte binary signature**
- **No** activation device RSA private key field (by design).

Saved decode pattern matches `fairplayd-extract/FairPlayKeyData.bin` style container.

---

## fairplayd.O2 (still separate)

| Component | Private key |
|-----------|-------------|
| **mobileactivationd** activation identity | Keychain / `SecKeyRef` |
| **fairplayd.3333…** FairPlay leaf | **White-box** in `fairplayd.O2` (no PEM in file) |

Tracing **mobileactivationd** does **not** reveal the **fairplayd** white-box key.

---

## Hook points to **capture PEM** (device / emulator)

| Address | What to dump |
|---------|----------------|
| **0xa410** after `blx 0x117e2c` | `SecKeyRef` pub/priv → export via `SecKeyCopyExternalRepresentation` or `lockcrypto_create_pem_from_key` |
| **0x94e0** / **0x9800** return | Same, after keychain load |
| **0xc580** entry/exit | Message hash + **signature** (for Bellcore on **activation** key if you fault CRT) |
| **fairplayd** `RSASign` | Bellcore on **FairPlay** leaf modulus `E3F5…` |

Use `fairplayd-extract/bellcore_recover_rsa.py` once you have `(m, sig_ok, sig_faulty)` for the modulus you care about.

---

## Related strings (file offsets)

| String | Offset |
|--------|--------|
| `lockcrypto_genenerate_keypair` | 0xc030a |
| `lockcrypto_private_key_from_pem_data` | 0xc07f9 |
| `lockcrypto_create_pem_from_key` | 0xc0289 |
| `load_identity` | 0xc468d |
| `store_identity` | 0xc46ff |
| `failed to add identity to keychain` | 0xc470e |