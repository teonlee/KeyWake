// KeyWake — wrong-PIN counter and auto-wipe state machine.
// SPDX-License-Identifier: Apache-2.0
#include "pin_guard.h"

kw_guard_result kw_guard_unlock(const kw_guard_io *io, const char *pin,
                                char out[KW_PIN_SECRET_MAX + 1],
                                size_t *out_len, uint32_t *remaining) {
  if (remaining) *remaining = 0;
  if (out_len) *out_len = 0;
  if (!io || !out || !out_len) return KW_GUARD_STORAGE;
  if (!kw_pin_format_ok(pin)) return KW_GUARD_BAD_FORMAT;

  uint8_t blob[KW_PIN_BLOB_LEN];
  if (io->load_blob(io->ctx, blob) != 0) {
    kw_wipe(blob, sizeof blob);
    return KW_GUARD_DISABLED;
  }

  uint32_t fails = 0;
  if (io->load_fails(io->ctx, &fails) != 0) {
    kw_wipe(blob, sizeof blob);
    return KW_GUARD_STORAGE;
  }
  // Persist the attempt first. Saturate instead of wrapping.
  if (fails < 0xffffffffu) ++fails;
  if (io->save_fails(io->ctx, fails) != 0) {
    kw_wipe(blob, sizeof blob);
    return KW_GUARD_STORAGE;
  }
  if (fails > KW_PIN_MAX_FAILS) {
    kw_wipe(blob, sizeof blob);
    io->wipe(io->ctx);
    return KW_GUARD_WIPED;
  }

  int rc = kw_pin_open(pin, blob, out, out_len, io->progress, io->ctx);
  kw_wipe(blob, sizeof blob);
  if (rc == KW_OK) {
    io->save_fails(io->ctx, 0);
    return KW_GUARD_OK;
  }
  kw_wipe(out, KW_PIN_SECRET_MAX + 1);
  *out_len = 0;
  if (fails >= KW_PIN_MAX_FAILS) {
    io->wipe(io->ctx);
    return KW_GUARD_WIPED;
  }
  if (remaining) *remaining = KW_PIN_MAX_FAILS - fails;
  return KW_GUARD_WRONG;
}
