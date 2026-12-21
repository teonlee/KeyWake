// KeyWake — wrong-PIN counter and auto-wipe state machine.
// SPDX-License-Identifier: Apache-2.0
//
// Rules (all persistent state lives behind the io callbacks, i.e. NVS):
//  1. A PIN that is not 4-6 digits is rejected without touching the counter.
//  2. The failure counter is incremented and persisted BEFORE decryption is
//     attempted, so cutting power mid-attempt still costs an attempt.
//  3. A correct PIN resets the counter to 0.
//  4. The 5th wrong PIN (KW_PIN_MAX_FAILS) wipes the encrypted blob and turns
//     PIN mode off. If a stale counter already exceeds the limit (power was
//     cut after the increment of the 5th attempt) the blob is wiped without
//     another decryption try. At most 5 decryptions can ever be attempted.
#pragma once
#include "pin_crypto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KW_PIN_MAX_FAILS 5u

typedef struct {
  void *ctx;
  int (*load_fails)(void *ctx, uint32_t *fails);  // 0 = ok (missing -> 0)
  int (*save_fails)(void *ctx, uint32_t fails);   // 0 = committed
  int (*load_blob)(void *ctx, uint8_t blob[KW_PIN_BLOB_LEN]);  // 0 = present
  int (*wipe)(void *ctx);  // erase blob + counter, PIN mode off; 0 = ok
  kw_progress_fn progress;
} kw_guard_io;

typedef enum {
  KW_GUARD_OK = 0,      // out holds the decrypted secret
  KW_GUARD_BAD_FORMAT,  // not 4-6 digits; counter untouched
  KW_GUARD_WRONG,       // wrong PIN; *remaining attempts left
  KW_GUARD_WIPED,       // limit reached; blob erased, PIN mode off
  KW_GUARD_DISABLED,    // no blob stored
  KW_GUARD_STORAGE,     // could not persist the counter; nothing attempted
} kw_guard_result;

kw_guard_result kw_guard_unlock(const kw_guard_io *io, const char *pin,
                                char out[KW_PIN_SECRET_MAX + 1],
                                size_t *out_len, uint32_t *remaining);

#ifdef __cplusplus
}
#endif
