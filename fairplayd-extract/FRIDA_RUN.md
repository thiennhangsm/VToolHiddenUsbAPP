# Running Frida for fairplayd.O2 (armv7)

## What ran on this Mac

| Step | Result |
|------|--------|
| `pip install frida-tools` in `.venv` | OK |
| USB iOS device | **Not connected** (`frida.get_usb_device` fails) |
| Attach macOS `/System/.../fairplayd` | **Permission denied** (needs **sudo** in Terminal) |
| Attach spawned `/bin/sleep` from Cursor sandbox | **Permission denied** (run from **Terminal.app**) |

**fairplayd.O2** is **armv7 iOS** — it does **not** execute on macOS. Hooks in `hook_fairplayd_armv7.js` only apply on a **32-bit iOS** process (jailbroken device + **frida-server** matching Frida version).

---

## A) iOS device (real leaf key `E3F56EA1…`)

1. Jailbroken **32-bit** or armv7 userspace device (or Corellium armv7 VM).
2. Install **frida-server** on device (same major as host: `frida --version`).
3. USB + trust; `iproxy` if needed.
4. On Mac Terminal:

```bash
cd /Users/kratiusserver/KratiusProc-build-mac/fairplayd-extract
source .venv/bin/activate
python -c "import frida; print(frida.get_usb_device())"
python run_frida_capture.py --usb --duration 120
```

5. On device: trigger **activation** or **FairPlay** (play protected content).
6. Collect **128-byte** `memcpy` lines from log; for Bellcore you need **faulted** signature too.
7. Save hex files under `captures/`:

   - `m_ok.hex` — padded hash / DigestInfo (32–128 bytes as captured)
   - `sig_ok.hex` — correct 128-byte signature
   - `sig_faulty.hex` — faulted 128-byte signature

8. Recover:

```bash
python bellcore_recover_rsa.py \
  --m 0x$(cat captures/m_ok.hex) \
  --sig-correct 0x$(cat captures/sig_ok.hex) \
  --sig-faulty 0x$(cat captures/sig_faulty.hex) \
  > fairplayd_leaf_recovered.pem
openssl rsa -in fairplayd_leaf_recovered.pem -noout -modulus
```

---

## B) macOS CoreFP fairplayd (smoke test only — **not** O2 key)

```bash
cd /Users/kratiusserver/KratiusProc-build-mac/fairplayd-extract
sudo .venv/bin/python run_frida_capture.py --local-macos --duration 30
```

Confirms Frida inject; modulus **`E3F56EA1…`** will **not** appear (different binary).

---

## C) Host pipeline (no device)

```bash
./run_pipeline.sh
```

Runs Bellcore self-test + cert check; Frida step may skip if attach fails.

---

## mobileactivationd (activation keychain key)

Separate from fairplayd leaf — on armv7 iOS device:

```bash
frida -U -n mobileactivationd -l hook_mobileactivationd_armv7.js
```