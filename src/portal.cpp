// KeyWake — captive setup portal (open AP "KeyWake-Setup", 192.168.4.1).
// Built only on the Arduino-ESP32 core: WiFi, WebServer, DNSServer.
// SPDX-License-Identifier: Apache-2.0
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cJSON.h>
#include <esp_random.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "pin_crypto.h"
#include "bemfa_parse.h"
#include "portal_gz.h"  // generated from web/portal.html by scripts/embed_ui.py

namespace {

const IPAddress kApIp(192, 168, 4, 1);
WebServer server(80);
DNSServer dns;
bool configured = false;

enum class Test : uint8_t { Idle, Testing, Connected, Failed, Saved };
enum class PinAction : uint8_t { Keep, Replace, Erase };

struct Pending {
  Settings s;
  PinAction pin;
  uint8_t blob[KW_PIN_BLOB_LEN];
};
Pending pending{};
Test test = Test::Idle;
uint32_t testStart = 0, rebootAt = 0;
char testMessage[96] = "";
char testIp[16] = "";

void wipePending() { kw_wipe(&pending, sizeof pending); }

void setBanner(const char *text) {
  strlcpy(state.banner, text, sizeof state.banner);
}

// ------------------------------------------------------------- validation
bool validSsid(const char *s) {
  size_t n = s ? strlen(s) : 0;
  return n >= 1 && n <= 32;
}
bool validWifiPass(const char *s) {
  size_t n = strlen(s);
  if (n == 0) return true;  // open network
  if (n == 64) {
    for (size_t i = 0; i < n; ++i)
      if (!isxdigit((unsigned char)s[i])) return false;
    return true;
  }
  if (n < 8 || n > 63) return false;
  for (size_t i = 0; i < n; ++i)
    if (s[i] < 32 || s[i] > 126) return false;
  return true;
}
// <digits>:<letters, digits, _ or ->
bool validToken(const char *s) {
  const char *colon = strchr(s, ':');
  if (!colon) return false;
  size_t id = colon - s, rest = strlen(colon + 1);
  if (id < 5 || id > 15 || rest < 30 || rest > 64) return false;
  for (const char *p = s; p < colon; ++p)
    if (!isdigit((unsigned char)*p)) return false;
  for (const char *p = colon + 1; *p; ++p)
    if (!isalnum((unsigned char)*p) && *p != '_' && *p != '-') return false;
  return true;
}
bool parseChatId(const char *s, int64_t &out) {
  size_t n = strlen(s);
  if (n < 1 || n > 15) return false;
  int64_t v = 0;
  for (size_t i = 0; i < n; ++i) {
    if (!isdigit((unsigned char)s[i])) return false;
    v = v * 10 + (s[i] - '0');
  }
  out = v;
  return v > 0;
}
bool validTz(const char *s) {
  size_t n = strlen(s);
  if (n < 3 || n >= sizeof(Settings::tz)) return false;
  for (size_t i = 0; i < n; ++i)
    if (!isalnum((unsigned char)s[i]) && !strchr("+-:,./<>", s[i])) return false;
  return true;
}

const char *str(cJSON *o, const char *k) {
  const char *v = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, k));
  return v ? v : "";
}
bool flag(cJSON *o, const char *k) {
  return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, k));
}
void scrub(cJSON *node) {
  for (; node; node = node->next) {
    if (node->valuestring) kw_wipe(node->valuestring, strlen(node->valuestring));
    scrub(node->child);
  }
}

// --------------------------------------------------------------- responses
void noCache() {
  server.sendHeader("Cache-Control", "no-store");
}
void sendJson(int code, cJSON *obj) {
  char *text = cJSON_PrintUnformatted(obj);
  noCache();
  server.send(code, "application/json", text ? text : "{}");
  cJSON_free(text);
  cJSON_Delete(obj);
}
void fail(const char *field, const char *error) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", false);
  if (field) cJSON_AddStringToObject(o, "field", field);
  cJSON_AddStringToObject(o, "error", error);
  sendJson(400, o);
}
void redirect() {
  server.sendHeader("Location", "http://192.168.4.1/", true);
  noCache();
  server.send(302, "text/plain", "");
}

const char *testName() {
  switch (test) {
    case Test::Testing: return "testing";
    case Test::Connected: return "connected";
    case Test::Failed: return "failed";
    case Test::Saved: return "saved";
    default: return "idle";
  }
}

// ---------------------------------------------------------------- handlers
void handleRoot() {
  server.sendHeader("Content-Encoding", "gzip");
  noCache();
  server.send_P(200, "text/html; charset=utf-8", (const char *)PORTAL_GZ, PORTAL_GZ_LEN);
}

void handleStatus() {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "mode", "setup");
  cJSON_AddStringToObject(o, "version", KEYWAKE_VERSION);
  cJSON_AddStringToObject(o, "board", kBoardName);
  cJSON_AddBoolToObject(o, "usb", usbReady());
  cJSON_AddBoolToObject(o, "configured", configured);
  cJSON_AddStringToObject(o, "ssid", settings.ssid);
  cJSON_AddBoolToObject(o, "has_wifi_password", settings.wifiPass[0] != 0);
  // Never send the token back; a masked hint is enough to recognise it.
  char masked[24] = "";
  size_t tl = strlen(settings.token);
  if (tl > 8) snprintf(masked, sizeof masked, "••••••%s", settings.token + tl - 4);
  cJSON_AddStringToObject(o, "token_hint", masked);
  char chat[24] = "";
  if (settings.chatId > 0) snprintf(chat, sizeof chat, "%lld", (long long)settings.chatId);
  cJSON_AddStringToObject(o, "chat_id", chat);
  cJSON_AddStringToObject(o, "tz", settings.tz);
  cJSON_AddStringToObject(o, "trigger", settings.trigger == Trigger::Bemfa ? "bemfa" : "telegram");
  char uidHint[24] = "";
  size_t ul = strlen(settings.bemfaUid);
  if (ul > 4) snprintf(uidHint, sizeof uidHint, "••••%s", settings.bemfaUid + ul - 4);
  cJSON_AddStringToObject(o, "bemfa_uid_hint", uidHint);
  cJSON_AddStringToObject(o, "bemfa_topic", settings.bemfaTopic[0] ? settings.bemfaTopic : "keywake006");
  cJSON_AddStringToObject(o, "bemfa_keyword", settings.bemfaKeyword);
  cJSON_AddBoolToObject(o, "has_bemfa_password", settings.bemfaSecret[0] != 0);
  bool pin = store::hasPin();
  uint32_t fails = 0;
  if (pin) store::loadPinFails(fails);
  cJSON_AddBoolToObject(o, "pin_mode", pin);
  cJSON_AddNumberToObject(o, "pin_fails", fails);
  cJSON_AddNumberToObject(o, "pin_iterations", KW_PIN_DEFAULT_ITERATIONS);
  cJSON *t = cJSON_AddObjectToObject(o, "test");
  cJSON_AddStringToObject(t, "state", testName());
  cJSON_AddStringToObject(t, "message", testMessage);
  cJSON_AddStringToObject(t, "ip", testIp);
  sendJson(200, o);
}

void handleScan() {
  if (test == Test::Testing) return fail(nullptr, "Busy testing Wi-Fi. Try again in a moment.");
  int n = WiFi.scanNetworks(false, false);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", n >= 0);
  cJSON *list = cJSON_AddArrayToObject(o, "networks");
  // Strongest first, one entry per SSID, hidden networks skipped.
  for (int i = 0; i < n && n > 0; ++i) {
    String ssid = WiFi.SSID(i);
    if (!ssid.length()) continue;
    int best = i;
    bool seen = false;
    for (int j = 0; j < n; ++j) {
      if (j == i || WiFi.SSID(j) != ssid) continue;
      if (j < i && WiFi.RSSI(j) >= WiFi.RSSI(i)) seen = true;
      if (WiFi.RSSI(j) > WiFi.RSSI(best)) best = j;
    }
    if (seen || best != i) continue;
    cJSON *e = cJSON_CreateObject();
    cJSON_AddStringToObject(e, "ssid", ssid.c_str());
    cJSON_AddNumberToObject(e, "rssi", WiFi.RSSI(i));
    cJSON_AddBoolToObject(e, "secure", WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    cJSON_AddItemToArray(list, e);
  }
  WiFi.scanDelete();
  sendJson(200, o);
}

void sealProgress(void *) {
  esp_task_wdt_reset();
  vTaskDelay(1);
}

void startTest() {
  test = Test::Testing;
  testStart = millis();
  testMessage[0] = testIp[0] = 0;
  snprintf(testMessage, sizeof testMessage, "Connecting to “%s”…", pending.s.ssid);
  setBanner("Testing Wi-Fi...");
  WiFi.disconnect(false, false);
  WiFi.begin(pending.s.ssid, pending.s.wifiPass);
}

bool commit() {
  bool ok = store::saveSettings(pending.s);
  bool chatChanged = configured && pending.s.chatId != settings.chatId;
  if (pending.pin == PinAction::Replace) ok &= store::savePinBlob(pending.blob);
  else if (pending.pin == PinAction::Erase || chatChanged) store::erasePin();
  wipePending();
  return ok;
}

void handleSave() {
  if (test == Test::Testing) return fail(nullptr, "Already testing Wi-Fi. Please wait.");
  String raw = server.arg("plain");
  cJSON *in = cJSON_Parse(raw.c_str());
  kw_wipe((void *)raw.c_str(), raw.length());
  if (!in) return fail(nullptr, "Invalid request.");

  wipePending();
  Settings &p = pending.s;
  const char *ssid = str(in, "ssid");
  const char *wpass = str(in, "wifi_password");
  const char *token = str(in, "token");
  const char *chat = str(in, "chat_id");
  const char *tz = str(in, "tz");
  const char *trigger = str(in, "trigger");
  bool bemfa = !strcmp(trigger, "bemfa");
  const char *uid = str(in, "bemfa_uid");
  const char *topic = str(in, "bemfa_topic");
  const char *keyword = str(in, "bemfa_keyword");
  bool pinOn = flag(in, "pin_enabled");
  const char *mac = str(in, "mac_password");
  const char *pin = str(in, "pin");
  const char *pin2 = str(in, "pin_confirm");
  bool skipTest = flag(in, "skip_test");
  bool hadPin = store::hasPin();
  const char *err = nullptr, *where = nullptr;

  if (!validSsid(ssid)) where = "ssid", err = "Enter a network name of 1–32 characters.";
  else {
    strlcpy(p.ssid, ssid, sizeof p.ssid);
    // Blank password on the saved network keeps the saved password.
    if (!*wpass && configured && !strcmp(ssid, settings.ssid))
      strlcpy(p.wifiPass, settings.wifiPass, sizeof p.wifiPass);
    else if (!validWifiPass(wpass))
      where = "wifi_password", err = "Wi-Fi passwords are 8–63 characters (or 64 hex digits).";
    else strlcpy(p.wifiPass, wpass, sizeof p.wifiPass);
  }
  // Keep the other mode's saved credentials so switching back does not lose them.
  strlcpy(p.token, settings.token, sizeof p.token);
  p.chatId = settings.chatId;
  strlcpy(p.bemfaUid, settings.bemfaUid, sizeof p.bemfaUid);
  strlcpy(p.bemfaTopic, settings.bemfaTopic[0] ? settings.bemfaTopic : "keywake006", sizeof p.bemfaTopic);
  strlcpy(p.bemfaKeyword, settings.bemfaKeyword, sizeof p.bemfaKeyword);
  strlcpy(p.bemfaSecret, settings.bemfaSecret, sizeof p.bemfaSecret);
  p.trigger = bemfa ? Trigger::Bemfa : Trigger::Telegram;

  if (!bemfa && !err) {
    if (!*token && settings.token[0]) strlcpy(p.token, settings.token, sizeof p.token);
    else if (!validToken(token))
      where = "token", err = "That doesn’t look like a bot token (digits:letters from @BotFather).";
    else strlcpy(p.token, token, sizeof p.token);
  }
  if (!bemfa && !err && !parseChatId(chat, p.chatId))
    where = "chat_id", err = "Chat ID must be your personal numeric ID (digits only).";
  if (bemfa && !err) {
    if (!*uid && settings.bemfaUid[0]) strlcpy(p.bemfaUid, settings.bemfaUid, sizeof p.bemfaUid);
    else if (!kw_bemfa_uid_ok(uid))
      where = "bemfa_uid", err = "Paste the private key (UID) from bemfa.com.";
    else strlcpy(p.bemfaUid, uid, sizeof p.bemfaUid);
  }
  if (bemfa && !err) {
    if (!*topic) strlcpy(p.bemfaTopic, "keywake006", sizeof p.bemfaTopic);
    else if (!kw_bemfa_topic_ok(topic))
      where = "bemfa_topic", err = "Topic: letters, digits, - or _, up to 32 characters.";
    else strlcpy(p.bemfaTopic, topic, sizeof p.bemfaTopic);
  }
  if (bemfa && !err) {
    size_t kn = strlen(keyword);
    if (kn > 32) where = "bemfa_keyword", err = "Keyword is too long.";
    else {
      for (size_t i = 0; i < kn; ++i)
        if ((unsigned char)keyword[i] < 33 || (unsigned char)keyword[i] > 126 || keyword[i] == '&' || keyword[i] == '=')
          where = "bemfa_keyword", err = "Keyword: printable characters, no spaces.";
      if (!err) strlcpy(p.bemfaKeyword, keyword, sizeof p.bemfaKeyword);
    }
  }
  if (!err) strlcpy(p.tz, *tz && validTz(tz) ? tz : settings.tz, sizeof p.tz);

  bool chatChanged = !bemfa && configured && p.chatId != settings.chatId;
  if (bemfa && !err) {
    size_t macLen = strlen(mac);
    if (!macLen && settings.bemfaSecret[0]) {
      // keep stored Mac password
    } else if (!kw_secret_format_ok(mac, macLen)) {
      where = "mac_password", err = "Enter your Mac login password (1–64 characters on a US keyboard).";
    } else {
      strlcpy(p.bemfaSecret, mac, sizeof p.bemfaSecret);
    }
    pending.pin = PinAction::Keep;
  } else if (!err && !pinOn) pending.pin = PinAction::Erase;
  else if (!err && !*mac && !*pin && !*pin2 && hadPin && !chatChanged) pending.pin = PinAction::Keep;
  else if (!err) {
    size_t macLen = strlen(mac);
    if (!macLen && hadPin && chatChanged)
      where = "mac_password",
      err = "The Chat ID changed, so the stored PIN unlock is cleared. Re-enter your Mac password and a PIN, or turn PIN unlock off.";
    else if (!kw_secret_format_ok(mac, macLen))
      where = "mac_password", err = "Mac password: 1–64 printable US-keyboard characters.";
    else if (!kw_pin_format_ok(pin)) where = "pin", err = "PIN must be 4–6 digits.";
    else if (strcmp(pin, pin2)) where = "pin_confirm", err = "PINs don’t match.";
    else {
      uint8_t salt[KW_PIN_SALT_LEN], iv[KW_PIN_IV_LEN];
      esp_fill_random(salt, sizeof salt);  // hardware RNG (RF is on: true random)
      esp_fill_random(iv, sizeof iv);
      setBanner("Encrypting...");
      int rc = kw_pin_seal(pin, mac, macLen, KW_PIN_DEFAULT_ITERATIONS, salt, iv,
                           pending.blob, sealProgress, nullptr);
      kw_wipe(salt, sizeof salt);
      kw_wipe(iv, sizeof iv);
      if (rc != KW_OK) where = "pin", err = "Encryption failed. Please try again.";
      else pending.pin = PinAction::Replace;
    }
  }
  scrub(in);
  cJSON_Delete(in);
  if (err) {
    wipePending();
    setBanner("");
    return fail(where, err);
  }

  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  if (skipTest) {
    bool ok = commit();
    test = ok ? Test::Saved : Test::Failed;
    strlcpy(testMessage, ok ? "Saved without testing. Restarting…" : "Could not write settings.",
            sizeof testMessage);
    if (ok) rebootAt = millis() + 3000;
    setBanner(ok ? "Saved. Restarting..." : "Save failed");
  } else {
    startTest();
  }
  cJSON_AddStringToObject(o, "state", testName());
  sendJson(200, o);
}

void handleReset() {
  store::factoryReset();
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  sendJson(200, o);
  setBanner("Factory reset. Restarting...");
  rebootAt = millis() + 1500;
}

void pollTest() {
  if (test != Test::Testing) return;
  wl_status_t st = WiFi.status();
  uint32_t elapsed = millis() - testStart;
  if (st == WL_CONNECTED) {
    strlcpy(testIp, WiFi.localIP().toString().c_str(), sizeof testIp);
    if (commit()) {
      test = Test::Connected;
      snprintf(testMessage, sizeof testMessage, "Connected. Saved. Restarting into normal mode…");
      setBanner("Wi-Fi OK. Restarting...");
      rebootAt = millis() + 5000;
    } else {
      test = Test::Failed;
      strlcpy(testMessage, "Connected, but settings could not be written.", sizeof testMessage);
    }
    return;
  }
  const char *why = nullptr;
  if (st == WL_CONNECT_FAILED && elapsed > 4000) why = "Wi-Fi password was rejected.";
  else if (st == WL_NO_SSID_AVAIL && elapsed > 8000) why = "Network not found nearby.";
  else if (elapsed > 20000) why = "Timed out connecting to the network.";
  if (!why) return;
  WiFi.disconnect(false, false);
  wipePending();
  test = Test::Failed;
  strlcpy(testMessage, why, sizeof testMessage);
  setBanner("Wi-Fi test failed");
}

}  // namespace

namespace portal {

void begin(bool isConfigured) {
  configured = isConfigured;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(kApIp, kApIp, IPAddress(255, 255, 255, 0));
  WiFi.softAP(kSetupSsid);  // open network, setup only
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.setTTL(0);
  dns.start(53, "*", kApIp);  // every name resolves to the portal

  server.on("/", HTTP_GET, handleRoot);
  server.on("/index.html", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/api/save", HTTP_POST, handleSave);
  server.on("/api/reset", HTTP_POST, handleReset);
  // Captive-portal probes: anything but the "success" answer opens the sheet.
  for (const char *probe : {"/hotspot-detect.html", "/library/test/success.html",
                            "/generate_204", "/gen_204", "/ncsi.txt",
                            "/connecttest.txt", "/redirect", "/canonical.html",
                            "/success.txt"})
    server.on(probe, redirect);
  server.on("/favicon.ico", [] { server.send(204); });
  server.onNotFound(redirect);
  server.begin();
  setBanner(configured ? "Editing saved settings" : "Waiting for settings");
}

void loop() {
  dns.processNextRequest();
  server.handleClient();
  pollTest();
  if (rebootAt && int32_t(millis() - rebootAt) >= 0) {
    server.stop();
    ESP.restart();
  }
}

}  // namespace portal
