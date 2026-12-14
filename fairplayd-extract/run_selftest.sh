#!/bin/sh
# Verify bellcore_recover_rsa.py math + PEM export (synthetic key — NOT fairplayd).
set -e
cd "$(dirname "$0")"
.venv/bin/python << 'PY'
import math
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.hazmat.primitives.serialization import load_pem_private_key
from bellcore_recover_rsa import bellcore_factor, recover_pem

key = rsa.generate_private_key(public_exponent=65537, key_size=1024)
priv = key.private_numbers()
n, e, p, q, d = priv.public_numbers.n, priv.public_numbers.e, priv.p, priv.q, priv.d
m = 0xDEADBEEFCAFEBABE
s_ok = pow(m, d, n)
dp, dq = d % (p - 1), d % (q - 1)
sp = pow(m, dp, p)
sq_bad = (pow(m, dq, q) + 1) % q
qinv = pow(q, -1, p)
s_bad = sq_bad + (sp - sq_bad) * qinv % p * q
g = bellcore_factor(n, e, m, s_bad)
pem = recover_pem(g, n // g, e)
k2 = load_pem_private_key(pem, password=None)
assert k2.private_numbers().public_numbers.n == n
print("OK: Bellcore + PEM pipeline works")
PY