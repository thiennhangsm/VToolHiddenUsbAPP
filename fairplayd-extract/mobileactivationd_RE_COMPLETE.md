# mobileactivationd — reverse-engineering summary (armv7)

Target: `MobileActivation-96.60.1` / Aug 2016 (`mobileactivationd` from Telegram)

## Static conclusion (this binary)

| Scan | Result |
|------|--------|
| `BEGIN RSA PRIVATE KEY` / PKCS#1 RSAPrivateKey blobs | **0** |
| Fairplayd modulus `E3F56EA1…` | **not present** |
| Private key material | Only via **Security.framework APIs** at runtime |

RE confirms: **`sub_b888` signs with a `SecKeyRef` loaded from keychain**, not with bytes in the Mach-O.

---

## Architecture: three functions you named

```
                    ┌─────────────────────────────────────┐
                    │  create_activation_info @ ~0x13bf8 │
                    │  (also 0x146xx, 0x155xx → sub_b888)   │
                    └─────────────────┬───────────────────┘
                                      │ bl 0xb888
                                      ▼
┌──────────────────────┐     ┌────────────────────────────────────────┐
│ sub_11a34 @ 0x11a34  │     │ sub_b888 @ 0xb888                         │
│  bl 0xa410 @ 0x11b10 │     │  if (mode==1) bl 0x9800 → sub_94e0      │
└──────────┬───────────┘     │  bl 0xc580 (sign)                       │
           │                 │  bl 0x1b450 (keychain query)            │
           ▼                 │  SecIdentityCopyPrivateKey @ 0xbbf2      │
 sub_a410 @ 0xa410            └────────────────────────────────────────┘
  SecKeyGeneratePair @ 0xa4c4              │
  SecItemAdd @ 0x1b838 (elsewhere)         │ uses key from
           │                               ▼
           └──────── keychain ──────► com.apple.lockdown.identity.activation
```

**`sub_b888` does not call `sub_a410`.** Relationship is **sequential product logic**: generate once (or factory identity), then **`sub_b888` loads and signs**.

---

## `sub_1b450` — keychain query builder

Used at:

- `0x94fc` — inside **`sub_94e0`**
- `0xb476` — **`load_identity`** path (`0xb428`)
- `0xbbe0` — end of **`sub_b888`**

Builds `NSDictionary` for **`SecItemCopyMatching`** @ **`0x1b572`** with attributes including:

| Attribute | String offset (file) |
|-----------|----------------------|
| `kSecAttrLabel` | `0x11cc00` |
| `kSecClass` | `0x11cc14` |
| `kSecClassIdentity` | `0x11cc21` |
| `kSecReturnRef` | `0x11ccd3` |
| Label value | `com.apple.lockdown.identity.activation` @ **`0xc4666`**

---

## `sub_94e0` @ `0x94e0` — `use_existing_identity`

1. `sub_1b450` → query dictionary on stack (`sp+0x20`).
2. If `want_priv` (`r11`): **`SecIdentityCopyPrivateKey`** @ `0x9512`.
3. **`sub_a124`**: `SecKeyCopyAttributeDictionary` @ `0xa154` — set label/type on keys.
4. If out-ptrs `r5`/`r6`: copy **public** / **private** `SecKeyRef` (+ retain).
5. Optional PEM: **`SecIdentityCopyCertificate`** → **`sub_a204`** → **`0xad08`** (`SecKeyCreateRSAPrivateKey` from PEM bytes).
6. **Return @ `0x96b4`:** `mov r0, r8` → **`SecKeyRef` private key** (or `0` on failure).

**`sub_9800` @ `0x9800`:** `sub_94e0(0, 0, sp, 0)`; returns that **`SecKeyRef`** to caller.

---

## `sub_a410` @ `0xa410` — `generate_keypair`

1. Builds `CFDictionary` attributes (`kSecAttrKeyTypeRSA`, size from caller).
2. **`SecKeyGeneratePair`** @ **`0xa4c4`** (`r0` = bits; **`0x11b0c` sets `0x400`** = 1024).
3. **`sub_a124`** on pub/priv with label strings (e.g. `0xa981` PC-relative).
4. Writes `SecKeyRef` to caller out-parameters (`sp+4` / `sp+8` in `sub_11a34`).
5. Persistence: **`SecItemAdd`** @ **`0x1b838`** (identity dictionary).

---

## `sub_b888` @ `0xb888` — sign pipeline

**Entry args (from `0x13c3a`):** `r0` = activation context, `r1`=0, `r2`=0, `r3` = out-ptr.

| PC | Action |
|----|--------|
| `0xb910` | Save context → `[sp,#0x48]` |
| `0xbadc` | Branch if inner `r4==1` (signing mode) |
| `0xbade` | **`load_identity`** → private key available |
| `0xbae8` | `r2 = load_identity()` return |
| `0xbb22` | `sub_c580(context@r5)` |
| `0xbb24` | → **`sub_c580`** |
| `0xbc0e` | **`lockcrypto_sign`** @ `0xa5d0` |
| `0xa63a` | **`SecKeyRawSign`** (`pad = 0x8002` PKCS1-SHA1) |

**`sub_c580`:** Parses ObjC context (`[sp,#0x54]` → field `+0x18` = **`SecKeyRef`**), builds digest (SHA1 via CoreCrypto path), calls **`lockcrypto_sign`**.

**Error strings:** `0xc0f76` fairplay activation signature, `0xc11b7` activation signature, `0xc0e62` Failed to copy private key.

---

## `lockcrypto_*` map (in-binary, not Security.framework tarball)

| String | Role |
|--------|------|
| `0xc039f` `lockcrypto_sign` | → `0xa5d0` → `SecKeyRawSign` |
| `0xc0289` `lockcrypto_create_pem_from_key` | PEM export helper (needs live `SecKeyRef`) |
| `0xc07f9` `lockcrypto_private_key_from_pem_data` | → `0xad08` |
| `0xc030a` `lockcrypto_genenerate_keypair` | Wrapper around `sub_a410` path |

---

## Security.framework (your folder)

`mobileactivationd` **imports** Security symbols; your **`Security.framework` bundle has no `Security` dylib** — only helpers. RE still valid: imports resolve on **device** `Security.framework`.

---

## fairplayd.O2 (same project, different key)

| Item | Offset (O2 file) |
|------|------------------|
| Leaf cert `fairplayd.3333…` | `0x80a478`–`0x80a6b0` |
| Extra RSA **public** after cert | `0x80a6b0` (mod `4BF63618…`) |

Code references `0x80a*` constants (e.g. `0x33048`, `0x36390`) for cert table / signing — **white-box**, not `sub_b888` / keychain.

**fairplayd leaf hooks:** [`hook_fairplayd_O2_armv7.md`](hook_fairplayd_O2_armv7.md) · [`hook_fairplayd_armv7.js`](hook_fairplayd_armv7.js)

---

## Extracting the activation private key (best path after static RE)

1. Run **`hook_mobileactivationd_armv7.js`** on **armv7** `mobileactivationd` during activation.
2. Capture at **`0x96b4`**, **`0xa4c4`**, or **`0xa63a`** — dump **`SecKeyCopyExternalRepresentation`** (script included).
3. Alternatively trigger **`lockcrypto_create_pem_from_key`** path in-process once `SecKeyRef` is known.

**No amount of offline disassembly of this Mach-O alone prints PEM** — the secret is **`SecKeyRef` in keychain / Secure Enclave**, exactly as Apple's design.

---

## IDA / Ghidra names (suggested)

| Offset | Name |
|--------|------|
| `0xb888` | `sign_activation_or_fairplay_blob` |
| `0xc580` | `format_and_sign_with_context` |
| `0xa5d0` | `lockcrypto_sign` |
| `0x94e0` | `use_existing_identity` |
| `0x9800` | `load_identity` |
| `0xa410` | `generate_rsa_keypair` |
| `0x11a34` | `objc_generate_and_store_identity` |
| `0x1b450` | `build_activation_identity_query` |
| `0xad08` | `lockcrypto_private_key_from_pem_data` |
| `0xa204` | `lockcrypto_pem_export_helper` |