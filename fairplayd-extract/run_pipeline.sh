#!/bin/sh
# Host pipeline: tooling check → Bellcore self-test → Frida capture attempt → recovery helper
set -e
cd "$(dirname "$0")"
PY=.venv/bin/python
FRIDA_DURATION="${FRIDA_DURATION:-20}"

echo "=== 1) Bellcore self-test (synthetic) ==="
./run_selftest.sh

echo "=== 2) Verify fairplayd.O2 leaf cert on disk ==="
$PY << 'PY'
from pathlib import Path
import subprocess, tempfile
pem = Path("fairplayd_identity.pem")
if not pem.exists():
    raise SystemExit("missing fairplayd_identity.pem")
out = subprocess.check_output(["openssl", "x509", "-in", str(pem), "-noout", "-subject", "-modulus"], text=True)
print(out.strip())
assert "fairplayd.3333" in out
PY

echo "=== 3) Frida capture (USB iOS if present, else macOS fairplayd probe) ==="
$PY run_frida_capture.py --duration "$FRIDA_DURATION" || true

echo "=== 4) Recovery (only if frida_capture_log.json has sig pairs + you add fault) ==="
if [ -f captures/m_faulty.hex ] && [ -f captures/m_ok.hex ] && [ -f captures/sig_ok.hex ] && [ -f captures/sig_faulty.hex ]; then
  $PY bellcore_recover_rsa.py \
    --m "0x$(cat captures/m_ok.hex)" \
    --sig-correct "0x$(cat captures/sig_ok.hex)" \
    --sig-faulty "0x$(cat captures/sig_faulty.hex)" \
    > fairplayd_leaf_recovered.pem
  openssl rsa -in fairplayd_leaf_recovered.pem -noout -modulus
else
  echo "No Bellcore capture files in captures/ yet."
  echo "After iOS Frida run, save: m_ok.hex, sig_ok.hex, sig_faulty.hex (128-byte hex each)."
fi