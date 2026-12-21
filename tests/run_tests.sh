#!/usr/bin/env bash
# Host unit tests for the PIN crypto + auto-wipe state machine.
# Needs a C compiler and Mbed TLS 4.x (PSA API) on the host:
#   macOS:  brew install mbedtls
#   Debian: build Mbed TLS 4.x from source, or set MBEDTLS_PREFIX.
# Optional: python3 with `cryptography` for the independent AES-GCM cross-check.
set -euo pipefail
cd "$(dirname "$0")/.."

PREFIX="${MBEDTLS_PREFIX:-}"
if [[ -z "$PREFIX" ]] && command -v brew >/dev/null 2>&1; then
  PREFIX="$(brew --prefix mbedtls 2>/dev/null || true)"
fi
PREFIX="${PREFIX:-/usr/local}"
CC="${CC:-cc}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

echo "== Building host tests against Mbed TLS at $PREFIX"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -D_GNU_SOURCE \
  -Isrc -I"$PREFIX/include" \
  src/pin_crypto.c src/pin_guard.c tests/host/test_pin.c \
  "$PREFIX/lib/libtfpsacrypto.a" -o "$OUT/test_pin" 2>/dev/null ||
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -D_GNU_SOURCE \
  -Isrc -I"$PREFIX/include" \
  src/pin_crypto.c src/pin_guard.c tests/host/test_pin.c \
  -L"$PREFIX/lib" -lmbedcrypto -o "$OUT/test_pin"

echo "== Running C tests"
"$OUT/test_pin" "$OUT/vector.json"

echo "== Python cross-check (hashlib.pbkdf2_hmac + cryptography AESGCM)"
PY="${PYTHON:-python3}"
set +e
"$PY" tests/host/crosscheck.py "$OUT/vector.json"
rc=$?
set -e
if [[ $rc -eq 77 ]]; then
  echo "(skipped: pip install cryptography to enable)"
elif [[ $rc -ne 0 ]]; then
  exit $rc
fi
echo "== ALL HOST TESTS PASSED"
