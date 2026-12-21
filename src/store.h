// KeyWake — persistent settings in NVS (Preferences namespace "keywake").
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "pin_crypto.h"

struct Settings {
  char ssid[33];
  char wifiPass[65];
  char token[96];
  int64_t chatId;
  char tz[48];
};

namespace store {
// Fills s from NVS. Returns true when Wi-Fi SSID, bot token and chat id are
// all present (i.e. the device can run in normal mode).
bool load(Settings &s);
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
