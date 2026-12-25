// KeyWake — persistent settings in NVS.
// SPDX-License-Identifier: Apache-2.0
#include "store.h"

#include <Preferences.h>
#include <string.h>

namespace {
constexpr const char *NS = "keywake";
constexpr const char *K_SSID = "ssid";
constexpr const char *K_WPASS = "wpass";
constexpr const char *K_TOKEN = "token";
constexpr const char *K_CHAT = "chat";
constexpr const char *K_TZ = "tz";
constexpr const char *K_BLOB = "pin_blob";
constexpr const char *K_FAILS = "pin_fails";
constexpr const char *K_SETUP = "boot_setup";
constexpr const char *K_MODE = "mode";
constexpr const char *K_BUID = "buid";
constexpr const char *K_BTOPIC = "btopic";
constexpr const char *K_BKEY = "bkey";
constexpr const char *K_BMAC = "bmac";
constexpr const char *kDefaultTopic = "keywake006";

// Each call opens and closes its own handle; NVS itself is thread-safe.
struct Nvs {
  Preferences p;
  bool ok;
  explicit Nvs(bool readOnly) { ok = p.begin(NS, readOnly); }
  ~Nvs() { if (ok) p.end(); }
};

void readStr(Preferences &p, const char *key, char *out, size_t cap) {
  out[0] = 0;
  if (p.isKey(key)) p.getString(key, out, cap);
  out[cap - 1] = 0;
}
}  // namespace

namespace store {

bool load(Settings &s) {
  memset(&s, 0, sizeof s);
  strlcpy(s.tz, "UTC0", sizeof s.tz);
  Nvs n(false);  // read-write so the namespace is created on first boot
  if (!n.ok) return false;
  readStr(n.p, K_SSID, s.ssid, sizeof s.ssid);
  readStr(n.p, K_WPASS, s.wifiPass, sizeof s.wifiPass);
  readStr(n.p, K_TOKEN, s.token, sizeof s.token);
  if (n.p.isKey(K_TZ)) readStr(n.p, K_TZ, s.tz, sizeof s.tz);
  if (!s.tz[0]) strlcpy(s.tz, "UTC0", sizeof s.tz);
  s.chatId = n.p.isKey(K_CHAT) ? n.p.getLong64(K_CHAT, 0) : 0;
  // Absent mode key: firmware saved before Bemfa. Keep Telegram.
  uint8_t mode = n.p.isKey(K_MODE) ? n.p.getUChar(K_MODE, 0) : 0;
  s.trigger = mode == 1 ? Trigger::Bemfa : Trigger::Telegram;
  readStr(n.p, K_BUID, s.bemfaUid, sizeof s.bemfaUid);
  readStr(n.p, K_BTOPIC, s.bemfaTopic, sizeof s.bemfaTopic);
  if (!s.bemfaTopic[0]) strlcpy(s.bemfaTopic, kDefaultTopic, sizeof s.bemfaTopic);
  readStr(n.p, K_BKEY, s.bemfaKeyword, sizeof s.bemfaKeyword);
  readStr(n.p, K_BMAC, s.bemfaSecret, sizeof s.bemfaSecret);
  return configured(s);
}

bool configured(const Settings &s) {
  if (!s.ssid[0]) return false;
  if (s.trigger == Trigger::Bemfa) return s.bemfaUid[0] && s.bemfaSecret[0];
  return s.token[0] && s.chatId > 0;
}

bool saveSettings(const Settings &s) {
  Nvs n(false);
  if (!n.ok) return false;
  bool ok = n.p.putString(K_SSID, s.ssid) == strlen(s.ssid);
  ok &= n.p.putString(K_WPASS, s.wifiPass) == strlen(s.wifiPass);
  ok &= n.p.putString(K_TOKEN, s.token) == strlen(s.token);
  ok &= n.p.putLong64(K_CHAT, s.chatId) == sizeof(int64_t);
  ok &= n.p.putString(K_TZ, s.tz) == strlen(s.tz);
  ok &= n.p.putUChar(K_MODE, s.trigger == Trigger::Bemfa ? 1 : 0) == sizeof(uint8_t);
  ok &= n.p.putString(K_BUID, s.bemfaUid) == strlen(s.bemfaUid);
  const char *topic = s.bemfaTopic[0] ? s.bemfaTopic : kDefaultTopic;
  ok &= n.p.putString(K_BTOPIC, topic) == strlen(topic);
  ok &= n.p.putString(K_BKEY, s.bemfaKeyword) == strlen(s.bemfaKeyword);
  ok &= n.p.putString(K_BMAC, s.bemfaSecret) == strlen(s.bemfaSecret);
  return ok;
}

bool hasPin() {
  Nvs n(true);
  return n.ok && n.p.getBytesLength(K_BLOB) == KW_PIN_BLOB_LEN;
}

bool loadPinBlob(uint8_t blob[KW_PIN_BLOB_LEN]) {
  Nvs n(true);
  if (!n.ok || n.p.getBytesLength(K_BLOB) != KW_PIN_BLOB_LEN) return false;
  return n.p.getBytes(K_BLOB, blob, KW_PIN_BLOB_LEN) == KW_PIN_BLOB_LEN &&
         kw_pin_blob_ok(blob, KW_PIN_BLOB_LEN);
}

bool savePinBlob(const uint8_t blob[KW_PIN_BLOB_LEN]) {
  Nvs n(false);
  if (!n.ok) return false;
  bool ok = n.p.putBytes(K_BLOB, blob, KW_PIN_BLOB_LEN) == KW_PIN_BLOB_LEN;
  ok &= n.p.putUInt(K_FAILS, 0) == sizeof(uint32_t);
  return ok;
}

bool erasePin() {
  Nvs n(false);
  if (!n.ok) return false;
  if (n.p.isKey(K_BLOB)) n.p.remove(K_BLOB);
  if (n.p.isKey(K_FAILS)) n.p.remove(K_FAILS);
  return !n.p.isKey(K_BLOB);
}

bool loadPinFails(uint32_t &fails) {
  Nvs n(true);
  if (!n.ok) return false;
  fails = n.p.isKey(K_FAILS) ? n.p.getUInt(K_FAILS, 0) : 0;
  return true;
}

bool savePinFails(uint32_t fails) {
  Nvs n(false);
  // putUInt commits before returning (nvs_commit), so the value survives a
  // power cut that happens right after this call.
  return n.ok && n.p.putUInt(K_FAILS, fails) == sizeof(uint32_t);
}

void requestSetup() {
  Nvs n(false);
  if (n.ok) n.p.putUChar(K_SETUP, 1);
}

bool takeSetupRequest() {
  Nvs n(false);
  if (!n.ok || !n.p.isKey(K_SETUP)) return false;
  n.p.remove(K_SETUP);
  return true;
}

void factoryReset() {
  Nvs n(false);
  if (n.ok) n.p.clear();
}

}  // namespace store
