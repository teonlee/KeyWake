// Host unit tests for src/pin_crypto.c and src/pin_guard.c.
// Built against the host's Mbed TLS 4.x / TF-PSA-Crypto by tests/run_tests.sh.
// SPDX-License-Identifier: Apache-2.0
#include <psa/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pin_crypto.h"
#include "pin_guard.h"

static int failures, checks;
#define CHECK(cond, ...)                                     \
  do {                                                       \
    ++checks;                                                \
    if (!(cond)) {                                           \
      ++failures;                                            \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);          \
      printf(__VA_ARGS__);                                   \
      printf("\n");                                          \
    }                                                        \
  } while (0)

static void hex(const uint8_t *p, size_t n, char *out) {
  for (size_t i = 0; i < n; ++i) sprintf(out + 2 * i, "%02x", p[i]);
}

static const uint8_t SALT[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
static const uint8_t IV[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
static const char *SECRET = "correct horse battery staple!";
#define ITER KW_PIN_MIN_ITERATIONS

// ---------------------------------------------------------------- PBKDF2
static void test_pbkdf2_vectors(void) {
  printf("PBKDF2-HMAC-SHA256 known-answer vectors\n");
  struct { uint32_t c; const char *dk; } v[] = {
      {1, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"},
      {2, "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43"},
      {4096, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a"},
  };
  for (size_t i = 0; i < sizeof v / sizeof *v; ++i) {
    uint8_t dk[32];
    char h[65];
    int rc = kw_pbkdf2_sha256((const uint8_t *)"password", 8,
                              (const uint8_t *)"salt", 4, v[i].c, dk, 32, NULL, NULL);
    hex(dk, 32, h);
    CHECK(rc == KW_OK && !strcmp(h, v[i].dk), "c=%u got %s", v[i].c, h);
  }
  // Multi-block output (40 bytes) — RFC 7914 style long password/salt.
  uint8_t dk[40];
  char h[81];
  kw_pbkdf2_sha256((const uint8_t *)"passwordPASSWORDpassword", 24,
                   (const uint8_t *)"saltSALTsaltSALTsaltSALTsaltSALTsalt", 36, 4096,
                   dk, 40, NULL, NULL);
  hex(dk, 40, h);
  CHECK(!strcmp(h, "348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1c635518c7dac47e9"),
        "40-byte output got %s", h);
}

static void test_pbkdf2_vs_psa(void) {
#if defined(PSA_WANT_ALG_PBKDF2_HMAC)
  printf("PBKDF2 cross-check against psa_key_derivation(PSA_ALG_PBKDF2_HMAC)\n");
  const char *pin = "482916";
  uint8_t mine[32], ref[32];
  kw_pbkdf2_sha256((const uint8_t *)pin, 6, SALT, 16, ITER, mine, 32, NULL, NULL);
  psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
  psa_status_t s = psa_key_derivation_setup(&op, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256));
  if (!s) s = psa_key_derivation_input_integer(&op, PSA_KEY_DERIVATION_INPUT_COST, ITER);
  if (!s) s = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT, SALT, 16);
  if (!s) s = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_PASSWORD,
                                             (const uint8_t *)pin, 6);
  if (!s) s = psa_key_derivation_output_bytes(&op, ref, 32);
  psa_key_derivation_abort(&op);
  CHECK(s == PSA_SUCCESS, "psa pbkdf2 status %d", (int)s);
  CHECK(!memcmp(mine, ref, 32), "manual PBKDF2 != PSA PBKDF2");
#else
  printf("PBKDF2 PSA cross-check skipped (PSA_ALG_PBKDF2_HMAC not built)\n");
#endif
}

// ---------------------------------------------------------------- seal/open
static void test_roundtrip(void) {
  printf("AES-256-GCM seal/open round trip\n");
  uint8_t blob[KW_PIN_BLOB_LEN];
  char out[KW_PIN_SECRET_MAX + 1];
  size_t n = 0;
  CHECK(kw_pin_seal("482916", SECRET, strlen(SECRET), ITER, SALT, IV, blob, NULL, NULL) == KW_OK,
        "seal");
  CHECK(kw_pin_blob_ok(blob, sizeof blob), "blob header");
  CHECK(memmem(blob, sizeof blob, "horse", 5) == NULL, "plaintext visible in blob");
  CHECK(kw_pin_open("482916", blob, out, &n, NULL, NULL) == KW_OK, "open");
  CHECK(n == strlen(SECRET) && !strcmp(out, SECRET), "decrypted mismatch");

  // 64-char maximum and 1-char minimum secrets.
  char big[65];
  for (int i = 0; i < 64; ++i) big[i] = (char)(33 + i);
  big[64] = 0;
  CHECK(kw_pin_seal("0000", big, 64, ITER, SALT, IV, blob, NULL, NULL) == KW_OK, "seal 64");
  CHECK(kw_pin_open("0000", blob, out, &n, NULL, NULL) == KW_OK && n == 64 && !strcmp(out, big),
        "open 64");
  CHECK(kw_pin_seal("1234", "x", 1, ITER, SALT, IV, blob, NULL, NULL) == KW_OK, "seal 1");
  CHECK(kw_pin_open("1234", blob, out, &n, NULL, NULL) == KW_OK && n == 1 && out[0] == 'x', "open 1");
}

static void test_reject(void) {
  printf("Wrong PIN / tampering / bad input rejected\n");
  uint8_t blob[KW_PIN_BLOB_LEN], t[KW_PIN_BLOB_LEN];
  char out[KW_PIN_SECRET_MAX + 1];
  size_t n = 99;
  kw_pin_seal("482916", SECRET, strlen(SECRET), ITER, SALT, IV, blob, NULL, NULL);

  CHECK(kw_pin_open("482917", blob, out, &n, NULL, NULL) == KW_ERR_AUTH, "wrong PIN accepted");
  CHECK(n == 0 && out[0] == 0, "output not wiped on failure");
  CHECK(kw_pin_open("48291", blob, out, &n, NULL, NULL) == KW_ERR_AUTH, "prefix PIN accepted");

  int offsets[] = {KW_PIN_OFF_CT, KW_PIN_OFF_CT + 40, KW_PIN_OFF_TAG, KW_PIN_BLOB_LEN - 1,
                   KW_PIN_OFF_IV, KW_PIN_OFF_SALT, 4 /* iterations */, 3 /* pin len */};
  const char *names[] = {"ct[0]", "ct[40]", "tag[0]", "tag[15]", "iv", "salt", "iterations", "pin_len"};
  for (size_t i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
    memcpy(t, blob, sizeof t);
    t[offsets[i]] ^= offsets[i] == 3 ? 0x07 : 0x01;  // pin_len 6 -> 1 hits format check
    int rc = kw_pin_open("482916", t, out, &n, NULL, NULL);
    CHECK(rc == KW_ERR_AUTH || rc == KW_ERR_FORMAT, "tampered %s accepted (rc=%d)", names[i], rc);
  }
  memcpy(t, blob, sizeof t);
  t[3] = 5;  // still a valid length, but bound by the AAD
  CHECK(kw_pin_open("482916", t, out, &n, NULL, NULL) == KW_ERR_AUTH, "AAD pin_len edit accepted");

  const char *bad_pins[] = {"", "123", "1234567", "12a4", " 1234", "1234 ", "١٢٣٤"};
  for (size_t i = 0; i < sizeof bad_pins / sizeof *bad_pins; ++i)
    CHECK(!kw_pin_format_ok(bad_pins[i]), "bad PIN '%s' accepted", bad_pins[i]);
  CHECK(kw_pin_format_ok("0000") && kw_pin_format_ok("123456"), "good PIN rejected");
  CHECK(kw_pin_seal("1234", "", 0, ITER, SALT, IV, blob, NULL, NULL) == KW_ERR_INPUT, "empty secret");
  char big[66];
  memset(big, 'a', 65);
  big[65] = 0;
  CHECK(kw_pin_seal("1234", big, 65, ITER, SALT, IV, blob, NULL, NULL) == KW_ERR_INPUT, "65 chars");
  CHECK(kw_pin_seal("1234", "tab\there", 8, ITER, SALT, IV, blob, NULL, NULL) == KW_ERR_INPUT,
        "control char");
  CHECK(kw_pin_seal("1234", "abc", 3, KW_PIN_MIN_ITERATIONS - 1, SALT, IV, blob, NULL, NULL) ==
            KW_ERR_INPUT, "too few iterations");
}

// ---------------------------------------------------------------- guard
typedef struct {
  uint8_t blob[KW_PIN_BLOB_LEN];
  int has_blob;
  uint32_t fails;       // "NVS"
  int fail_save;        // simulate flash write failure
  int decrypt_calls;    // progress callbacks seen (proxy for decryption runs)
  uint32_t fails_seen_during_decrypt;
  int wipes;
} mock_nvs;

static int m_load_fails(void *c, uint32_t *f) { *f = ((mock_nvs *)c)->fails; return 0; }
static int m_save_fails(void *c, uint32_t f) {
  mock_nvs *m = c;
  if (m->fail_save) return -1;
  m->fails = f;
  return 0;
}
static int m_load_blob(void *c, uint8_t b[KW_PIN_BLOB_LEN]) {
  mock_nvs *m = c;
  if (!m->has_blob) return -1;
  memcpy(b, m->blob, KW_PIN_BLOB_LEN);
  return 0;
}
static int m_wipe(void *c) {
  mock_nvs *m = c;
  memset(m->blob, 0, sizeof m->blob);
  m->has_blob = 0;
  m->fails = 0;
  ++m->wipes;
  return 0;
}
static void m_progress(void *c) {
  mock_nvs *m = c;
  ++m->decrypt_calls;
  m->fails_seen_during_decrypt = m->fails;
}

static void mock_init(mock_nvs *m, kw_guard_io *io) {
  memset(m, 0, sizeof *m);
  kw_pin_seal("2468", SECRET, strlen(SECRET), ITER, SALT, IV, m->blob, NULL, NULL);
  m->has_blob = 1;
  io->ctx = m;
  io->load_fails = m_load_fails;
  io->save_fails = m_save_fails;
  io->load_blob = m_load_blob;
  io->wipe = m_wipe;
  io->progress = m_progress;
}

static void test_guard(void) {
  printf("PIN guard state machine (persist-before-check, 5-fail wipe)\n");
  mock_nvs m;
  kw_guard_io io;
  char out[KW_PIN_SECRET_MAX + 1];
  size_t n;
  uint32_t left;

  // A: four wrong PINs count down; counter is in "NVS" before decryption.
  mock_init(&m, &io);
  for (uint32_t i = 1; i <= 4; ++i) {
    m.decrypt_calls = 0;
    kw_guard_result r = kw_guard_unlock(&io, "1111", out, &n, &left);
    CHECK(r == KW_GUARD_WRONG, "attempt %u result %d", i, r);
    CHECK(left == 5 - i, "attempt %u remaining %u", i, left);
    CHECK(m.fails == i, "attempt %u persisted %u", i, m.fails);
    CHECK(m.decrypt_calls > 0 && m.fails_seen_during_decrypt == i,
          "attempt %u counter not persisted before decrypt (seen %u)", i, m.fails_seen_during_decrypt);
  }
  // The 5th wrong PIN wipes.
  kw_guard_result r = kw_guard_unlock(&io, "1111", out, &n, &left);
  CHECK(r == KW_GUARD_WIPED, "5th wrong -> %d", r);
  CHECK(!m.has_blob && m.wipes == 1, "blob not wiped after 5th wrong");
  r = kw_guard_unlock(&io, "2468", out, &n, &left);
  CHECK(r == KW_GUARD_DISABLED, "after wipe correct PIN -> %d", r);

  // B: correct PIN resets the counter.
  mock_init(&m, &io);
  for (int i = 0; i < 3; ++i) kw_guard_unlock(&io, "9999", out, &n, &left);
  CHECK(m.fails == 3, "3 wrong -> fails %u", m.fails);
  r = kw_guard_unlock(&io, "2468", out, &n, &left);
  CHECK(r == KW_GUARD_OK && !strcmp(out, SECRET) && n == strlen(SECRET), "correct PIN -> %d", r);
  CHECK(m.fails == 0, "counter not reset (%u)", m.fails);
  kw_wipe(out, sizeof out);

  // C: four wrong then correct on the 5th try still unlocks.
  mock_init(&m, &io);
  for (int i = 0; i < 4; ++i) kw_guard_unlock(&io, "9999", out, &n, &left);
  r = kw_guard_unlock(&io, "2468", out, &n, &left);
  CHECK(r == KW_GUARD_OK && m.fails == 0 && m.has_blob, "4 wrong + correct -> %d", r);

  // D: power cut after the 5th increment: counter=5 in NVS, blob intact.
  //    Next attempt (even with the right PIN) wipes without decrypting.
  mock_init(&m, &io);
  m.fails = 5;
  m.decrypt_calls = 0;
  r = kw_guard_unlock(&io, "2468", out, &n, &left);
  CHECK(r == KW_GUARD_WIPED && !m.has_blob && m.decrypt_calls == 0,
        "stale counter 5 -> %d (decrypts %d)", r, m.decrypt_calls);

  // E: "power cycle" between attempts: state is only what NVS holds.
  mock_init(&m, &io);
  kw_guard_unlock(&io, "1111", out, &n, &left);
  kw_guard_unlock(&io, "1111", out, &n, &left);
  mock_nvs saved = m;  // reboot: RAM gone, NVS kept
  m = saved;
  io.ctx = &m;
  r = kw_guard_unlock(&io, "1111", out, &n, &left);
  CHECK(r == KW_GUARD_WRONG && left == 2 && m.fails == 3, "after reboot remaining %u", left);

  // F: malformed PIN never touches the counter.
  mock_init(&m, &io);
  const char *bad[] = {"12", "abcd", "1234567", "", "12 34"};
  for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
    r = kw_guard_unlock(&io, bad[i], out, &n, &left);
    CHECK(r == KW_GUARD_BAD_FORMAT && m.fails == 0, "bad '%s' -> %d fails %u", bad[i], r, m.fails);
  }

  // G: if the counter cannot be persisted, nothing is decrypted.
  mock_init(&m, &io);
  m.fail_save = 1;
  m.decrypt_calls = 0;
  r = kw_guard_unlock(&io, "2468", out, &n, &left);
  CHECK(r == KW_GUARD_STORAGE && m.decrypt_calls == 0, "save failure -> %d", r);

  // H: PIN mode off.
  mock_init(&m, &io);
  m.has_blob = 0;
  CHECK(kw_guard_unlock(&io, "2468", out, &n, &left) == KW_GUARD_DISABLED, "no blob");
}

// Emits a vector for the independent Python cross-check.
static void emit_vector(const char *path) {
  uint8_t blob[KW_PIN_BLOB_LEN];
  char h[2 * KW_PIN_BLOB_LEN + 1];
  kw_pin_seal("482916", SECRET, strlen(SECRET), 100000, SALT, IV, blob, NULL, NULL);
  hex(blob, sizeof blob, h);
  FILE *f = fopen(path, "w");
  if (!f) { ++failures; return; }
  fprintf(f, "{\"pin\":\"482916\",\"secret\":\"%s\",\"blob\":\"%s\"}\n", SECRET, h);
  fclose(f);
  printf("Wrote cross-check vector (100000 iterations) to %s\n", path);
}

int main(int argc, char **argv) {
  if (psa_crypto_init() != PSA_SUCCESS) { puts("psa_crypto_init failed"); return 2; }
  test_pbkdf2_vectors();
  test_pbkdf2_vs_psa();
  test_roundtrip();
  test_reject();
  test_guard();
  if (argc > 1) emit_vector(argv[1]);
  printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
