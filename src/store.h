// KeyWake — persistent settings in NVS (Preferences namespace "keywake").
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "pin_crypto.h"

enum class Trigger : uint8_t { Telegram = 0, Bemfa = 1 };

struct Settings {
  char ssid[33];
  char wifiPass[65];
  char token[96];
  int64_t chatId;
  char tz[48];
  Trigger trigger;       // missing in NVS means Telegram (existing devices)
  char bemfaUid[65];
  char bemfaTopic[33];   // default keywake006 (Bemfa switch device)
  char bemfaKeyword[33]; // optional; empty means on / unlock / wake
  char bemfaSecret[65];  // Mac password kept on the board for switch unlocks
};

namespace store {
// Fills s from NVS. Returns true when the saved trigger mode has everything
// it needs to run in normal mode. Devices saved before Bemfa existed have no
// mode key and stay on Telegram.
bool load(Settings &s);
bool configured(const Settings &s);
// Writes everything in s. The caller wipes s afterwards.
bool saveSettings(const Settings &s);

bool hasPin();
bool loadPinBlob(uint8_t blob[KW_PIN_BLOB_LEN]);
// Stores a new blob and resets the failure counter.
bool savePinBlob(const uint8_t blob[KW_PIN_BLOB_LEN]);
// Erases the blob and the counter (PIN mode off).
bool erasePin();
bool loadPinFails(uint32_t &fails);
bool savePinFails(uint32_t fails);

// One-shot flag: reboot into setup mode.
void requestSetup();
bool takeSetupRequest();

// Clears the whole namespace.
void factoryReset();
}  // namespace store
