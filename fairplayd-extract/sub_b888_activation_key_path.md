# `sub_b888` vs `sub_a410` / `sub_94e0` — mobileactivationd (armv7)

Binary: `/Users/kratiusserver/Downloads/Telegram Desktop/mobileactivationd`  
Keychain label: `com.apple.lockdown.identity.activation`

## Important correction

**`sub_b888` does not call `sub_a410`.** They are different stages of the same *product* flow:

| Stage | Function | What happens to the private key |
|-------|----------|----------------------------------|
| **Create** (once) | **`sub_11a34`** → **`sub_a410`** @ `0x11b10` | **`SecKeyGeneratePair`** (1024-bit) → new **`SecKeyRef`** (pub/priv) |
| **Persist** | **`sub_1b838`** area → **`SecItemAdd`** @ stub `0x117e14` | Identity written to **keychain** (not left in the Mach-O) |
| **Load** | **`sub_9800`** → **`sub_94e0`** @ `0x9812` | **`sub_1b450`** builds query → **`SecItemCopyMatching`** @ `0x1b572` → **`SecIdentityCopyPrivateKey`** @ `0x117e0c` |
| **Sign** | **`sub_b888`** @ `0xbade` / `0xbb24` | **`load_identity`** then **`sub_c580`** → **`lockcrypto_sign`** @ `0xa5d0` → **`SecKeyRawSign`** @ `0xa63a` (`kSecPaddingPKCS1SHA1` / `0x8002`) |

So **`sub_b888` only uses an existing identity** (`sub_94e0` path). **Key generation is a sibling path**, not a callee inside `b888`.

---

## `sub_b888` @ `0xb888` — activation / FairPlay signature

**Callers (only 3):**

| Address | Context |
|---------|---------|
| `0x13c3a` | Activation-info builder (`create_activation_info` family) |
| `0x1466e` | “Failed to compute fairplay activation signature” / `0xdc` line ref |
| `0x1559c` | Related signature path |

**Core sequence (success path):**

```
0xb888   enter — large stack frame, digest / activation buffers
0xbade   bl 0x9800          load_identity wrapper
           └─ 0x9800 → 0x94e0(0,0,sp,0)   SecItem + identity refs
0xbb24   bl 0xc580          format + sign pipeline
           └─ 0xbc0e → 0xa5d0 lockcrypto_sign
                 └─ 0xa050     digest (SHA1 setup)
                 └─ 0xa63a     SecKeyRawSign(private SecKeyRef, …)
0xbbde   bl 0x17984         post-sign helper
0xbbe0   bl 0x1b450         keychain query builder (update / related item)
0xbbf2   blx SecIdentityCopyPrivateKey @ 0x117e0c
```

**On failure:** `sub_70a8` with strings from `activation_support.m` (e.g. `Failed to compute activation signature: %ld`, `Failed to compute fairplay activation signature: %ld`).

---

## `sub_94e0` @ `0x94e0` — use existing identity

```
0x94fc   bl 0x1b450              NSDictionary query (kSecClassIdentity, label, access group)
0x9502   if query built OK:
0x9510   SecIdentityCopyPrivateKey @ 0x117e0c  (when r11 set)
0x9574   SecIdentityCopyCertificate paths @ 0x117e08 / 0x117dfc
0x95a0   bl 0xa204                PEM / CFData path (optional export)
0x9812   only called from 0x9800 (used by sub_b888)
```

**`sub_a204` + `0xad08`** can turn PEM into **`SecKeyCreateRSAPrivateKey`** — input is **runtime PEM bytes**, not a blob inside the binary.

---

## `sub_a410` @ `0xa410` — generate new RSA pair

```
0x11af4  prepare out-ptrs for pub/priv refs
0x11b0c  mov r0, #0x400           1024-bit
0x11b10  bl 0xa410
0xa4c4   blx SecKeyGeneratePair @ 0x117e2c
0xa124   label / attribute strings on keys
```

**Single direct call** to `sub_a410` in the whole binary: **`0x11b10`** inside **`sub_11a34`**.

**Persist:** nearby activation code uses **`SecItemAdd`** @ **`0x1b838`** (after building identity dict via `sub_1b450`-style helpers).

---

## `load_identity` / `store_identity` (strings @ `0xc468d` / `0xc46ff`)

| Address | Role |
|---------|------|
| **`0xb428`** | **`load_identity`** orchestration: `0x9980` → optional **`0x1b450`** @ `0xb476` |
| **`0xf890`** | Helper used from **`0x9980`** (identity validation / store path) |
| **`~0x6dbxx`** | **`store_identity`** (string `store_identity` @ `0xc46ff`) — pairs with keygen / cert request flow |

FairPlay server blob storage is separate: `store_fairplay_blob` @ `0xbfc76` (not the RSA private exponent).

---

## Security.framework — what your tarball actually provides

| Component | Role |
|-----------|------|
| **`mobileactivationd`** | Imports **`SecKeyGeneratePair`**, **`SecKeyRawSign`**, **`SecItemCopyMatching`**, **`SecItemAdd`**, **`SecIdentityCopyPrivateKey`**, etc. — **calls go to on-device `Security.framework`**. |
| **`Security.framework` in Telegram** | **No `Security` dylib** — only `CloudKeychainProxy`, locales, bundles. **Cannot** export keys offline from this folder alone. |
| **`lockcrypto_*`** | **Statically inside `mobileactivationd`** — wraps the same Security APIs + PEM helpers. |

There are only **four** direct Security crypto stub sites in this binary:

- `0x117e2c` — `SecKeyGeneratePair` (`sub_a410`)
- `0x117e34` — `SecKeyRawSign` (`lockcrypto_sign`)
- `0x117e18` — `SecItemCopyMatching` (`sub_1b450`)
- `0x117e14` — `SecItemAdd` (store after keygen)

---

## Where the private key **is** (and is not)

| Location | Private key? |
|----------|----------------|
| Inside **`mobileactivationd` Mach-O** | **No** — only code + strings |
| After **`sub_a410` on a real device** | **Yes** — **`SecKeyRef`** → keychain via **`SecItemAdd`** |
| After **`sub_94e0` / `sub_b888`** | **Yes** — **handle** to key already in keychain; sign via **`SecKeyRawSign`** |
| Inside **`fairplayd.O2`** fairplayd leaf | **White-box** — different key domain than activation identity |

**Static reverse of `sub_b888` + partial Security.framework does not reveal PEM** because the secret never appears as plaintext in these files — only **handles** and **APIs**.

---

## Capture points (device / emulator)

| Hook | Export |
|------|--------|
| **`0xa4c4`** after `SecKeyGeneratePair` | New priv `SecKeyRef` → `lockcrypto_create_pem_from_key` @ string `0xc0289` |
| **`0x9510` / `0xad70`** | After keychain load / PEM import |
| **`0xa63a`** | Message + signature (Bellcore on **activation** key, not fairplayd leaf) |
| **`0xbade`** | Identity ref used for signing |

FairPlay **leaf** `fairplayd.3333…` remains in **`fairplayd.O2`**, not in this `sub_b888` chain.