# fairplayd extract tooling

## Setup

```bash
cd fairplayd-extract
python3 -m venv .venv
source .venv/bin/activate   # Windows: .venv\Scripts\activate
pip install -r requirements.txt
```

Installed here: **cryptography 51.0.1** in `.venv`.

## Recover fairplayd private PEM (Bellcore)

Requires signatures from a **hooked RSASign** (correct + faulted), not from static `.O2` parsing.

```bash
.venv/bin/python bellcore_recover_rsa.py \
  --m 0xYOUR_PKCS1_MESSAGE_INT \
  --sig-correct 0x... \
  --sig-faulty 0x...
```

Default `--n` is the **fairplayd.3333AF100127AF0003AF000001** public modulus.

Output: `-----BEGIN RSA PRIVATE KEY-----` on stdout. Redirect to a file:

```bash
.venv/bin/python bellcore_recover_rsa.py ... > fairplayd_recovered.pem
```

## Self-test (does not extract fairplayd)

```bash
./run_selftest.sh
```

Confirms Bellcore math + PEM export only (no `fairplayd.O2` involvement).

## Static extracts (public only)

- `fairplayd_identity.pem`, `fairplayd_rsa_public.pem` — from `fairplayd.O2`
- `playd_H2_*` — from `playd.H2`

See `FAIRPLAYD-O2-PRIVATE-KEY-REALITY.md` for methods already run on the binary.