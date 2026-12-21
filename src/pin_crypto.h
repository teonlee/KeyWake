// KeyWake — PIN-encrypted Mac password storage.
// SPDX-License-Identifier: Apache-2.0
//
// Pure C, PSA Crypto only (Mbed TLS 4.x / TF-PSA-Crypto). No Arduino
// dependencies, so the same file builds on the ESP32-S3 and on a host for
// unit tests (tests/host).
//
// Key derivation: PBKDF2-HMAC-SHA256(PIN, 16-byte random salt, N iterations)
//                 -> 256-bit AES key.
// Encryption:     AES-256-GCM, random 12-byte IV, 16-byte tag. The blob
//                 header (magic, version, PIN length, iteration count) is
//                 bound as additional authenticated data, so any edit to it
//                 fails the tag check.
// Plaintext:      [length byte][password][zero padding] = 65 bytes, so the
//                 ciphertext does not reveal the password length.
//
// Blob layout (KW_PIN_BLOB_LEN = 117 bytes, little-endian):
//   0   'K' 'W'        magic
//   2   version (1)
//   3   PIN length (4-6)
//   4   iterations (uint32)
//   8   salt[16]
//   24  iv[12]
//   36  ciphertext[65]
//   101 tag[16]
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_PIN_SALT_LEN 16
#define KW_PIN_IV_LEN 12
#define KW_PIN_TAG_LEN 16
#define KW_PIN_KEY_LEN 32
#define KW_PIN_SECRET_MAX 64
#define KW_PIN_PT_LEN (1 + KW_PIN_SECRET_MAX)
#define KW_PIN_HDR_LEN 8
#define KW_PIN_OFF_SALT 8
#define KW_PIN_OFF_IV (KW_PIN_OFF_SALT + KW_PIN_SALT_LEN)
#define KW_PIN_OFF_CT (KW_PIN_OFF_IV + KW_PIN_IV_LEN)
#define KW_PIN_OFF_TAG (KW_PIN_OFF_CT + KW_PIN_PT_LEN)
#define KW_PIN_BLOB_LEN (KW_PIN_OFF_TAG + KW_PIN_TAG_LEN)
#define KW_PIN_VERSION 1
#define KW_PIN_MIN_ITERATIONS 10000u
#define KW_PIN_MAX_ITERATIONS 2000000u
#ifndef KW_PIN_DEFAULT_ITERATIONS
#define KW_PIN_DEFAULT_ITERATIONS 100000u
#endif

enum {
  KW_OK = 0,
  KW_ERR_INPUT = -1,   // bad PIN/secret/parameter format
  KW_ERR_AUTH = -2,    // tag mismatch: wrong PIN or tampered blob
  KW_ERR_CRYPTO = -3,  // PSA failure
  KW_ERR_FORMAT = -4,  // blob header invalid
};

// Called every few thousand PBKDF2 iterations (feed a watchdog, yield).
typedef void (*kw_progress_fn)(void *ctx);

// Volatile-write wipe that the compiler cannot elide.
void kw_wipe(void *data, size_t len);

// 1 if pin is 4-6 ASCII digits and nothing else, else 0.
int kw_pin_format_ok(const char *pin);

// 1 if secret is 1-64 printable US-ASCII characters (0x20-0x7e), else 0.
int kw_secret_format_ok(const char *secret, size_t len);

// PBKDF2-HMAC-SHA256 built on PSA hash operations (works whether or not
// the PSA PBKDF2 derivation algorithm is compiled into the library).
int kw_pbkdf2_sha256(const uint8_t *password, size_t password_len,
                     const uint8_t *salt, size_t salt_len, uint32_t iterations,
                     uint8_t *out, size_t out_len,
                     kw_progress_fn progress, void *ctx);

// Encrypt secret under PIN. salt and iv must come from a CSPRNG.
int kw_pin_seal(const char *pin, const char *secret, size_t secret_len,
                uint32_t iterations, const uint8_t salt[KW_PIN_SALT_LEN],
                const uint8_t iv[KW_PIN_IV_LEN], uint8_t blob[KW_PIN_BLOB_LEN],
                kw_progress_fn progress, void *ctx);

// Header sanity check (magic, version, PIN length, iteration bounds).
int kw_pin_blob_ok(const uint8_t *blob, size_t len);

// Decrypt. On KW_OK, out holds a NUL-terminated secret (caller wipes it).
int kw_pin_open(const char *pin, const uint8_t blob[KW_PIN_BLOB_LEN],
                char out[KW_PIN_SECRET_MAX + 1], size_t *out_len,
                kw_progress_fn progress, void *ctx);

#ifdef __cplusplus
}
#endif
