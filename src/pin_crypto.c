// KeyWake — PIN-encrypted Mac password storage (see pin_crypto.h).
// SPDX-License-Identifier: Apache-2.0
#include "pin_crypto.h"

#include <psa/crypto.h>
#include <string.h>

#define HASH_BLOCK 64
#define HASH_LEN 32
#define PROGRESS_EVERY 2000u

void kw_wipe(void *data, size_t len) {
  volatile uint8_t *p = (volatile uint8_t *)data;
  while (len--) *p++ = 0;
}

int kw_pin_format_ok(const char *pin) {
  if (!pin) return 0;
  size_t n = 0;
  for (; pin[n]; ++n)
    if (n >= 6 || pin[n] < '0' || pin[n] > '9') return 0;
  return n >= 4;
}

int kw_secret_format_ok(const char *secret, size_t len) {
  if (!secret || !len || len > KW_PIN_SECRET_MAX) return 0;
  for (size_t i = 0; i < len; ++i)
    if (secret[i] < 32 || secret[i] > 126) return 0;
  return 1;
}

static void put_u32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get_u32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

// HMAC-SHA256 with precomputed inner/outer states, cloned per message.
static int hmac_once(const psa_hash_operation_t *inner,
                     const psa_hash_operation_t *outer, const uint8_t *a,
                     size_t a_len, const uint8_t *b, size_t b_len,
                     uint8_t mac[HASH_LEN]) {
  psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
  uint8_t tmp[HASH_LEN];
  size_t n = 0;
  psa_status_t s = psa_hash_clone(inner, &op);
  if (s == PSA_SUCCESS) s = psa_hash_update(&op, a, a_len);
  if (s == PSA_SUCCESS && b_len) s = psa_hash_update(&op, b, b_len);
  if (s == PSA_SUCCESS) s = psa_hash_finish(&op, tmp, sizeof tmp, &n);
  psa_hash_abort(&op);
  if (s == PSA_SUCCESS) s = psa_hash_clone(outer, &op);
  if (s == PSA_SUCCESS) s = psa_hash_update(&op, tmp, sizeof tmp);
  if (s == PSA_SUCCESS) s = psa_hash_finish(&op, mac, HASH_LEN, &n);
  psa_hash_abort(&op);
  kw_wipe(tmp, sizeof tmp);
  return s == PSA_SUCCESS ? KW_OK : KW_ERR_CRYPTO;
}

int kw_pbkdf2_sha256(const uint8_t *password, size_t password_len,
                     const uint8_t *salt, size_t salt_len, uint32_t iterations,
                     uint8_t *out, size_t out_len,
                     kw_progress_fn progress, void *ctx) {
  if (!out || !out_len || !iterations || (!password && password_len) ||
      (!salt && salt_len) || salt_len > 64)
    return KW_ERR_INPUT;
  if (psa_crypto_init() != PSA_SUCCESS) return KW_ERR_CRYPTO;

  uint8_t key[HASH_BLOCK] = {0};
  uint8_t pad[HASH_BLOCK];
  size_t n = 0;
  psa_status_t s = PSA_SUCCESS;
  if (password_len > HASH_BLOCK) {
    s = psa_hash_compute(PSA_ALG_SHA_256, password, password_len, key,
                         sizeof key, &n);
  } else if (password_len) {
    memcpy(key, password, password_len);
  }
  psa_hash_operation_t inner = PSA_HASH_OPERATION_INIT;
  psa_hash_operation_t outer = PSA_HASH_OPERATION_INIT;
  for (int i = 0; i < HASH_BLOCK; ++i) pad[i] = key[i] ^ 0x36;
  if (s == PSA_SUCCESS) s = psa_hash_setup(&inner, PSA_ALG_SHA_256);
  if (s == PSA_SUCCESS) s = psa_hash_update(&inner, pad, sizeof pad);
  for (int i = 0; i < HASH_BLOCK; ++i) pad[i] = key[i] ^ 0x5c;
  if (s == PSA_SUCCESS) s = psa_hash_setup(&outer, PSA_ALG_SHA_256);
  if (s == PSA_SUCCESS) s = psa_hash_update(&outer, pad, sizeof pad);
  kw_wipe(key, sizeof key);
  kw_wipe(pad, sizeof pad);

  int rc = s == PSA_SUCCESS ? KW_OK : KW_ERR_CRYPTO;
  uint8_t u[HASH_LEN], t[HASH_LEN], counter[4];
  uint32_t work = 0;
  for (uint32_t block = 1; rc == KW_OK && out_len; ++block) {
    counter[0] = (uint8_t)(block >> 24); counter[1] = (uint8_t)(block >> 16);
    counter[2] = (uint8_t)(block >> 8);  counter[3] = (uint8_t)block;
    rc = hmac_once(&inner, &outer, salt, salt_len, counter, 4, u);
    if (rc == KW_OK) memcpy(t, u, HASH_LEN);
    for (uint32_t i = 1; rc == KW_OK && i < iterations; ++i) {
      rc = hmac_once(&inner, &outer, u, HASH_LEN, NULL, 0, u);
      for (int j = 0; j < HASH_LEN; ++j) t[j] ^= u[j];
      if (progress && ++work % PROGRESS_EVERY == 0) progress(ctx);
    }
    size_t take = out_len < HASH_LEN ? out_len : HASH_LEN;
    if (rc == KW_OK) memcpy(out, t, take);
    out += take;
    out_len -= take;
  }
  psa_hash_abort(&inner);
  psa_hash_abort(&outer);
  kw_wipe(u, sizeof u);
  kw_wipe(t, sizeof t);
  return rc;
}

static int import_key(const uint8_t raw[KW_PIN_KEY_LEN], psa_key_usage_t usage,
                      psa_key_id_t *id) {
  psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&attr, 256);
  psa_set_key_usage_flags(&attr, usage);
  psa_set_key_algorithm(&attr, PSA_ALG_GCM);
  psa_set_key_lifetime(&attr, PSA_KEY_LIFETIME_VOLATILE);
  psa_status_t s = psa_import_key(&attr, raw, KW_PIN_KEY_LEN, id);
  psa_reset_key_attributes(&attr);
  return s == PSA_SUCCESS ? KW_OK : KW_ERR_CRYPTO;
}

static int derive(const char *pin, const uint8_t *blob, psa_key_usage_t usage,
                  psa_key_id_t *id, kw_progress_fn progress, void *ctx) {
  uint8_t raw[KW_PIN_KEY_LEN];
  int rc = kw_pbkdf2_sha256((const uint8_t *)pin, strlen(pin),
                            blob + KW_PIN_OFF_SALT, KW_PIN_SALT_LEN,
                            get_u32(blob + 4), raw, sizeof raw, progress, ctx);
  if (rc == KW_OK) rc = import_key(raw, usage, id);
  kw_wipe(raw, sizeof raw);
  return rc;
}

int kw_pin_blob_ok(const uint8_t *blob, size_t len) {
  if (!blob || len != KW_PIN_BLOB_LEN) return 0;
  uint32_t iterations = get_u32(blob + 4);
  return blob[0] == 'K' && blob[1] == 'W' && blob[2] == KW_PIN_VERSION &&
         blob[3] >= 4 && blob[3] <= 6 && iterations >= KW_PIN_MIN_ITERATIONS &&
         iterations <= KW_PIN_MAX_ITERATIONS;
}

int kw_pin_seal(const char *pin, const char *secret, size_t secret_len,
                uint32_t iterations, const uint8_t salt[KW_PIN_SALT_LEN],
                const uint8_t iv[KW_PIN_IV_LEN], uint8_t blob[KW_PIN_BLOB_LEN],
                kw_progress_fn progress, void *ctx) {
  if (!kw_pin_format_ok(pin) || !kw_secret_format_ok(secret, secret_len) ||
      !salt || !iv || !blob || iterations < KW_PIN_MIN_ITERATIONS ||
      iterations > KW_PIN_MAX_ITERATIONS)
    return KW_ERR_INPUT;
  if (psa_crypto_init() != PSA_SUCCESS) return KW_ERR_CRYPTO;

  memset(blob, 0, KW_PIN_BLOB_LEN);
  blob[0] = 'K'; blob[1] = 'W'; blob[2] = KW_PIN_VERSION;
  blob[3] = (uint8_t)strlen(pin);
  put_u32(blob + 4, iterations);
  memcpy(blob + KW_PIN_OFF_SALT, salt, KW_PIN_SALT_LEN);
  memcpy(blob + KW_PIN_OFF_IV, iv, KW_PIN_IV_LEN);

  uint8_t pt[KW_PIN_PT_LEN] = {0};
  pt[0] = (uint8_t)secret_len;
  memcpy(pt + 1, secret, secret_len);

  psa_key_id_t key = PSA_KEY_ID_NULL;
  int rc = derive(pin, blob, PSA_KEY_USAGE_ENCRYPT, &key, progress, ctx);
  uint8_t out[KW_PIN_PT_LEN + KW_PIN_TAG_LEN];
  size_t out_len = 0;
  if (rc == KW_OK) {
    psa_status_t s = psa_aead_encrypt(key, PSA_ALG_GCM, blob + KW_PIN_OFF_IV,
                                      KW_PIN_IV_LEN, blob, KW_PIN_HDR_LEN, pt,
                                      sizeof pt, out, sizeof out, &out_len);
    rc = s == PSA_SUCCESS && out_len == sizeof out ? KW_OK : KW_ERR_CRYPTO;
  }
  if (rc == KW_OK) memcpy(blob + KW_PIN_OFF_CT, out, sizeof out);
  else memset(blob, 0, KW_PIN_BLOB_LEN);
  psa_destroy_key(key);
  kw_wipe(pt, sizeof pt);
  kw_wipe(out, sizeof out);
  return rc;
}

int kw_pin_open(const char *pin, const uint8_t blob[KW_PIN_BLOB_LEN],
                char out[KW_PIN_SECRET_MAX + 1], size_t *out_len,
                kw_progress_fn progress, void *ctx) {
  if (out) kw_wipe(out, KW_PIN_SECRET_MAX + 1);
  if (out_len) *out_len = 0;
  if (!kw_pin_format_ok(pin) || !out || !out_len) return KW_ERR_INPUT;
  if (!kw_pin_blob_ok(blob, KW_PIN_BLOB_LEN)) return KW_ERR_FORMAT;
  if (psa_crypto_init() != PSA_SUCCESS) return KW_ERR_CRYPTO;

  psa_key_id_t key = PSA_KEY_ID_NULL;
  int rc = derive(pin, blob, PSA_KEY_USAGE_DECRYPT, &key, progress, ctx);
  uint8_t pt[KW_PIN_PT_LEN];
  size_t pt_len = 0;
  if (rc == KW_OK) {
    psa_status_t s = psa_aead_decrypt(
        key, PSA_ALG_GCM, blob + KW_PIN_OFF_IV, KW_PIN_IV_LEN, blob,
        KW_PIN_HDR_LEN, blob + KW_PIN_OFF_CT, KW_PIN_PT_LEN + KW_PIN_TAG_LEN,
        pt, sizeof pt, &pt_len);
    if (s == PSA_ERROR_INVALID_SIGNATURE) rc = KW_ERR_AUTH;
    else if (s != PSA_SUCCESS || pt_len != sizeof pt) rc = KW_ERR_CRYPTO;
  }
  if (rc == KW_OK) {
    size_t n = pt[0];
    if (!kw_secret_format_ok((const char *)pt + 1, n)) rc = KW_ERR_FORMAT;
    else {
      memcpy(out, pt + 1, n);
      out[n] = 0;
      *out_len = n;
    }
  }
  psa_destroy_key(key);
  kw_wipe(pt, sizeof pt);
  return rc;
}
