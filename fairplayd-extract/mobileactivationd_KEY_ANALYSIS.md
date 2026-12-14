# mobileactivationd key flow (armv7, MobileActivation 96.60.1)

Binary: `/Users/kratiusserver/Downloads/Telegram Desktop/mobileactivationd`  
Build: Aug 19 2016 — sources under `mobileactivationd/host.m`, `activation_support.m`.

**Important:** Device **activation identity** (RSA in keychain) is **not** the same as **FairPlay `fairplayd.*` white-box** signing keys in `fairplayd.O2`.

## Security / lockcrypto stack

| Layer | Role |
|--------|------|
| **Security.framework** | `SecKeyGeneratePair`, `SecItemCopyMatching` / `SecItemAdd`, `SecIdentityCreate`, `SecKeyRawSign`, policies (`SecPolicyCreateiPhoneActivation`, …) |
| **lockcrypto_*** (in-process)** | PEM encode/decode, `lockcrypto_genenerate_keypair`, `lockcrypto_sign`, `lockcrypto_identity_from_pem_data` |
| **Keychain label** | `com.apple.lockdown.identity.activation` (`load_identity` / `store_identity`) |

No `BEGIN RSA PRIVATE KEY` embedded in `mobileactivationd` (only error-string literals).

## Your IDA functions

### `sub_94e0` — use **existing** identity (keychain / references)

- **Called from** `0x9812` with `r0=r1=r3=0`, `r2` = stack out-ptr → typical “query existing keys” entry.
- **Flow (summary):**
  1. `sub_1b450` — builds **SecItem** query (`kSecClass`, `kSecClassIdentity`, access group, etc.) and **`SecItemCopyMatching`**-class path.
  2. If a persistent reference / item exists (`0x117e0c`, `0x117e08` stubs), copies **public** and **private** `SecKeyRef` out via `0x117e88` (`SecKeyCopy…` / ref resolve).
  3. Optional path via `sub_a204` + PEM strings — material for **cert + private key** pairing (`lockcrypto_identity_from_pem_data` family).
- **Strings:** `Failed to load existing identity`, `failed to retrieve device identity`.

### `sub_a410` — **generate new** RSA key pair

- **Called from** `0x11b10` with **`r0 = 0x400` (1024-bit)**.
- Builds **CF dictionaries** (`kSecAttrKeyTypeRSA`, `kSecAttrKeySizeInBits`, labels), then **`blx 0x117e2c`** → **`SecKeyGeneratePair`**.
- On success: `sub_a124` on generated keys (attribute / label strings such as activation identity naming), returns references written to caller’s out-parameters (`r10`, `r11` / cert index).
- **Strings:** `failed to generate public/private key pairs`, `lockcrypto_genenerate_keypair` (caller layer above this stub).

### `sub_b888` — **handles keys** for activation / signing pipeline

- **Called from** `0x13c3a`, `0x1466e`, `0x1559c` (activation info / FairPlay signature paths).
- Large stack frame (~4K+); initializes buffers, uses **ObjC + Security** stubs (`0x117e78`, `0x117e84`, `0x117e90`, `memset` at `0x117f80`).
- Feeds into flows that log:
  - `Failed to sign activation data with ref key`
  - `Failed to compute fairplay activation signature`
  - `Failed to compute activation signature`
- This is the **runtime** place that uses the **private `SecKeyRef`** (from `sub_94e0` or `sub_a410`) to sign **ActivationInfoXML** / FairPlay-related blobs — still **keychain-backed**, not a PEM inside `fairplayd.O2`.

## Call graph (simplified)

```
load_identity / store_identity
    └─ sub_94e0  (existing SecItem + refs)
    └─ sub_a410  (new SecKeyGeneratePair 1024-bit)

create_activation_info / fairplay signature
    └─ sub_b888  (sign with SecKey / lockcrypto_sign)
```

## Security.framework folder you have

Path: `Telegram Desktop/Security.framework/`

- **Missing** main `Security` Mach-O (normal on a partial copy from iOS).
- **`swcagent`** — helper executable (armv7).
- **`CloudKeychainProxy.bundle/CloudKeychainProxy`** — links `System/Library/Frameworks/Security.framework/Security` (device path); talks to **AppleKeyStore** / keychain sync — **not** a PEM key dump.
- Real crypto for `mobileactivationd` resolves **on device** via `/System/Library/Frameworks/Security.framework/Security`.

## How this relates to fairplayd.O2

| Component | Where private key lives |
|-----------|-------------------------|
| **Activation device RSA** | iOS **keychain** (`com.apple.lockdown.identity.activation`), created by `sub_a410` or loaded by `sub_94e0` |
| **FairPlay fairplayd leaf** | **White-box** in `fairplayd.O2` / `playd.H2`, **not** exported as PEM in the binary |

To obtain the **activation** private key: **keychain dump** from the phone, or **runtime hook** on `sub_a410` / `sub_94e0` / `SecKeyExport` / `lockcrypto_create_pem_from_key`.  
To obtain the **fairplayd** leaf key: still **Bellcore on fairplayd RSASign** or device-specific material — not `sub_*` in `mobileactivationd`.

## Suggested hook points (research)

| Address | Function | Hook goal |
|---------|----------|-----------|
| `0xa410` | `sub_a410` | Log/export pubkey+privkey right after `SecKeyGeneratePair` |
| `0x94e0` | `sub_94e0` | Log `SecKeyRef` / PEM after `SecItemCopyMatching` |
| `0xb888` | `sub_b888` | Capture message + signature (Bellcore on activation key if you fault CRT here) |

Use `bellcore_recover_rsa.py` only if you extract `(m, sig_ok, sig_faulty)` for the **same** modulus as the activation cert you care about.