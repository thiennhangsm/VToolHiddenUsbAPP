# fairplayd.O2 — armv7 hook plan (cert cluster → white-box sign → Bellcore)

Target file: `fairplayd.O2` (armv7, ~12 MB, **no** `LC_ENCRYPTION`)

Companion script: [`hook_fairplayd_armv7.js`](hook_fairplayd_armv7.js)  
Recovery: [`bellcore_recover_rsa.py`](bellcore_recover_rsa.py)

---

## 1. Static anchors (verified on your copy)

| Item | File offset | VA (load) | Notes |
|------|-------------|-----------|--------|
| Leaf X.509 `CN=fairplayd.3333AF100127AF0003AF000001` | **`0x80a478`** | **`0x80e478`** | __const section |
| CN string | `0x80a587` | ~`0x80e587` | inside cert |
| Cert end | `0x80a6b0` | `0x80e6b0` | 564-byte DER |
| Trailing SPKI (other RSA pub, mod `4BF63618…`) | `0x80a6b0` | `0x80e6b0` | **not** private key |
| **N** (leaf modulus) | in cert | — | `E3F56EA1…CAFD`, **e** = 65537 |
| `LC_MAIN` entry | `entryoff 0x6565a1` | **`0x6565a1`** | daemon entry |

**Rebase for Frida / IDA (PIE):**

```
hook_addr = module_base + (ida_va - 0x4000)
```

(`__TEXT` **vmaddr** = `0x4000` in this Mach-O.)

---

## 2. Code cluster: `movt …, #0x80a*` (cert / rodata table)

76 sites use high half `0x80a*`. Four stable trace points tied to table dispatch / obfuscated loader:

| IDA VA | Name (suggested) | RE note |
|--------|------------------|---------|
| **`0x36390`** | `wb_dispatch_cert_table` | `movt r2, #0x80a0`; mutates VM state `[ctx+0x464]` (XOR/rotate) |
| **`0x370da`** | `wb_dispatch_cert_table_2` | sibling path, same `0x80a6` half |
| **`0x83a02`** | `wb_dispatch_cert_table_3` | mid-image cluster |
| **`0xab512`** | `wb_dispatch_cert_table_4` | late-image cluster |
| **`0x33048`** | `wb_load_offset_80a5` | `movw r2, #0x80a5` — offset into `0x80a000` blob region |

Disassembly @ `0x36300–0x36400` is **not** normal RSA — it is **interpreter-style** loads/stores on a context block (`ldr r1, [r0, #0x464]` … `eor`/`ror`). Treat as **white-box entry**, not PEM storage.

**There are no direct `bl` callers into `0x363xx`** in a simple graph (OLLVM); use **trace + memcpy heuristic** instead of a single `RSASign` symbol.

---

## 3. Runtime hook strategy

### Phase A — Confirm image & cert

1. Attach Frida to **`fairplayd`** on **armv7** (32-bit) userspace.
2. Run [`hook_fairplayd_armv7.js`](hook_fairplayd_armv7.js) — verifies:
   - DER at **`0x80e478`**
   - Optional memory scan for modulus **`N`**

### Phase B — Trace signing

1. **Cluster hooks** at VAs in table above — log on activation / FairPlay XPC traffic (trigger activation or FairPlay play on test device).
2. **`memcpy(.,.,128)`** filter inside fairplayd — PKCS#1 v1.5 signatures are **128 bytes** for RSA-1024.
3. Log **source buffer** (padded hash **m**) and **destination** (signature **s**) when length = 128.

### Phase C — Bellcore fault (apsd / fairplayd family)

1. Capture **`m`**, **`sig_ok`** from correct run.
2. Inject **CRT fault** on mod-**q** leg during sign (hardware glitch, debugger patch on limb buffer, or patched white-box round) → **`sig_faulty`**.
3. Recover:

```bash
cd fairplayd-extract && source .venv/bin/activate
python bellcore_recover_rsa.py \
  --m 0x<digest_info_or_padded_hash> \
  --sig-correct 0x<128_byte_sig> \
  --sig-faulty 0x<128_byte_faulted_sig> \
  > fairplayd_leaf_recovered.pem
openssl rsa -in fairplayd_leaf_recovered.pem -noout -modulus
# must match E3F56EA1…
```

---

## 4. IDA / Ghidra setup

| Setting | Value |
|---------|--------|
| Arch | ARMv7, Thumb |
| Base | `0x4000` (or `0` if you prefer, then add `0x4000` to hook script) |
| Mark data | VA **`0x80e478`**, length **`0x238`** (cert + trailing SPKI) |
| Rename | `0x36390` → `wb_cert_table_dispatch` |
| Xrefs | Search immediate pool **`0x80a5xx`** / string `fairplayd.3333` @ file `0x80a587` |

Imports: **no** `SecKeyRawSign` in fairplayd — signing is **internal** (white-box), unlike `mobileactivationd`.

---

## 5. Relation to `mobileactivationd` / `sub_b888`

| | **mobileactivationd** | **fairplayd.O2** |
|--|-------------------------|------------------|
| Private key | Keychain `SecKeyRef` | White-box in-process |
| Sign API | `SecKeyRawSign` @ `0xa63a` | Internal @ `0x36390` region |
| Hook script | [`hook_mobileactivationd_armv7.js`](hook_mobileactivationd_armv7.js) | [`hook_fairplayd_armv7.js`](hook_fairplayd_armv7.js) |
| Leaf `E3F56EA1…` | **No** | **Yes** |

---

## 6. Files in this repo

| File | Purpose |
|------|---------|
| `fairplayd_identity.pem` / `fairplayd_rsa_public.pem` | Public leaf (verify recovery) |
| `fairplayd.O2_post_cert.bin` | Bytes after cert (analysis) |
| `bellcore_recover_rsa.py` | PEM from `(m, sig_ok, sig_faulty)` |
| `hook_fairplayd_plan.md` | Short checklist (superseded in detail by this doc) |

---

## 7. Success criteria

- [ ] Frida sees DER cert at `module_base + 0x80e478 - 0x4000`
- [ ] At least one **128-byte** `memcpy` inside fairplayd during FairPlay sign
- [ ] `bellcore_recover_rsa.py` output modulus = **`E3F56EA1…`**
- [ ] Optional: `openssl dgst -sha1 -sign fairplayd_leaf_recovered.pem` matches device behavior on test vector