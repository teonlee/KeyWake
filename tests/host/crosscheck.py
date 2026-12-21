#!/usr/bin/env python3
"""Independent cross-check of a KeyWake PIN blob.

Re-derives the key with hashlib.pbkdf2_hmac and decrypts with the
`cryptography` package's AES-GCM, using only the documented blob layout in
src/pin_crypto.h. Exits 0 on success, 1 on mismatch, 77 if `cryptography`
is not installed (skipped).
SPDX-License-Identifier: Apache-2.0
"""
import hashlib
import json
import struct
import sys

try:
    from cryptography.exceptions import InvalidTag
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
except ImportError:
    print("cryptography not installed: Python AES-GCM cross-check skipped")
    sys.exit(77)

vec = json.load(open(sys.argv[1]))
blob = bytes.fromhex(vec["blob"])
assert len(blob) == 117, len(blob)
assert blob[:3] == b"KW\x01", blob[:3]
pin_len = blob[3]
(iterations,) = struct.unpack("<I", blob[4:8])
salt, iv, ct_tag = blob[8:24], blob[24:36], blob[36:]
key = hashlib.pbkdf2_hmac("sha256", vec["pin"].encode(), salt, iterations, 32)
pt = AESGCM(key).decrypt(iv, ct_tag, blob[:8])
secret = pt[1 : 1 + pt[0]].decode()
ok = secret == vec["secret"] and pin_len == len(vec["pin"]) and len(pt) == 65
print(f"Python cross-check: iterations={iterations} pin_len={pin_len} "
      f"decrypt={'OK' if ok else 'MISMATCH'}")

wrong = hashlib.pbkdf2_hmac("sha256", b"000000", salt, iterations, 32)
try:
    AESGCM(wrong).decrypt(iv, ct_tag, blob[:8])
    print("Python cross-check: wrong PIN was ACCEPTED")
    ok = False
except InvalidTag:
    print("Python cross-check: wrong PIN rejected (InvalidTag)")
sys.exit(0 if ok else 1)
