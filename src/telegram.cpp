// KeyWake — Telegram Bot API long polling and command handling.
// SPDX-License-Identifier: Apache-2.0
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cJSON.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include "app.h"
#include "pin_guard.h"

namespace {

void scrub(cJSON *node) {
  for (; node; node = node->next) {
    if (node->valuestring) kw_wipe(node->valuestring, strlen(node->valuestring));
    scrub(node->child);
  }
}
cJSON *field(cJSON *obj, const char *key) {
  return cJSON_GetObjectItemCaseSensitive(obj, key);
}
double number(cJSON *obj, const char *key) {
  return cJSON_GetNumberValue(field(obj, key));
}
char *stringValue(cJSON *obj, const char *key) {
  return cJSON_GetStringValue(field(obj, key));
}

// One update per request. Keep the response out of the task stack.
constexpr size_t kCapacity = 65536;
char *body;

cJSON *request(const char *method, const char *payload) {
  WiFiClientSecure tls;
  tls.useBuiltinCACertBundle();
  tls.setHandshakeTimeout(10);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(8000);
  http.setTimeout(30000);
  char url[160];
  snprintf(url, sizeof url, "https://api.telegram.org/bot%s/%s", settings.token, method);
  bool begun = http.begin(tls, url);
  kw_wipe(url, sizeof url);
  if (!begun) return nullptr;
  http.addHeader("Content-Type", "application/json");
  int code = http.POST((uint8_t *)payload, strlen(payload));
  int len = http.getSize();
  cJSON *root = nullptr;
  if (code == 200 && len > 0 && len < int(kCapacity)) {
    auto &stream = http.getStream();
    // Secure clients can report -1 between TLS records.
    int received = 0;
    uint32_t start = millis();
    while (received < len && millis() - start < 10000) {
      int count = stream.read((uint8_t *)body + received, len - received);
      if (count > 0) received += count;
      else if (!stream.connected()) break;
      else delay(5);
    }
    if (received == len) {
      body[len] = 0;
      if (!strstr(body, "\\u0000")) root = cJSON_Parse(body);
    }
    kw_wipe(body, len + 1);
  }
  http.end();
  if (cJSON_IsTrue(field(root, "ok"))) return root;
  scrub(root);
  cJSON_Delete(root);
  return nullptr;
}

char reply[1024];

bool sendReply() {
  cJSON *msg = cJSON_CreateObject();
  cJSON_AddNumberToObject(msg, "chat_id", double(settings.chatId));
  cJSON_AddStringToObject(msg, "text", reply);
  char *json = cJSON_PrintUnformatted(msg);
  cJSON_Delete(msg);
  cJSON *result = json ? request("sendMessage", json) : nullptr;
  cJSON_free(json);
  bool ok = result != nullptr;
  scrub(result);
  cJSON_Delete(result);
  return ok;
}

void statusReply() {
  char now[32];
  stamp(now, sizeof now, "%d/%m %H:%M:%S");
  int64_t up = esp_timer_get_time() / 1000000;
  uint32_t fails = 0;
  bool pin = store::hasPin();
  if (pin) store::loadPinFails(fails);
  char pinLine[48];
  if (pin)
    snprintf(pinLine, sizeof pinLine, "ON (%lu/%u failed)", (unsigned long)fails,
             KW_PIN_MAX_FAILS);
  else strlcpy(pinLine, "OFF (zero storage)", sizeof pinLine);
  int n = snprintf(reply, sizeof reply,
      "KeyWake v%s · %s\n"
      "Wi-Fi: %s · %s · %d dBm\n"
      "Uptime: %lldd %02lld:%02lld:%02lld\n"
      "Time: %s\n"
      "USB HID: %s\n"
      "PIN mode: %s\n"
      "Last unlock: %s\n"
      "Unauthorized: %lu\n"
      "Recent:",
      KEYWAKE_VERSION, kBoardName, WiFi.SSID().c_str(),
      WiFi.localIP().toString().c_str(), int(WiFi.RSSI()), (long long)(up / 86400),
      (long long)(up / 3600 % 24), (long long)(up / 60 % 60), (long long)(up % 60), now,
      usbReady() ? "Ready" : "Not mounted", pinLine,
      *state.last ? state.last : "never", (unsigned long)state.denied);
  bool any = false;
  for (int i = 0; i < 5 && n > 0 && size_t(n) < sizeof reply; ++i) {
    if (!state.history[i][0]) continue;
    any = true;
    n += snprintf(reply + n, sizeof reply - n, "\n• %s", state.history[i]);
  }
  if (!any && n > 0 && size_t(n) < sizeof reply)
    strlcat(reply, " none yet", sizeof reply);
}

void helpReply() {
  bool pin = store::hasPin();
  snprintf(reply, sizeof reply,
      "KeyWake commands\n"
      "/status – Wi-Fi, uptime, USB, PIN mode, recent events\n"
      "/wake – press Return (wakes the display)\n"
      "%s\n"
      "/help – this list\n\n"
      "%s",
      pin ? "/unlock <PIN> – decrypt the stored Mac password and type it"
          : "/unlock <password> – type your Mac password, then Return",
      pin ? "PIN mode is ON. Your Mac password is stored encrypted; send only the 4–6 digit PIN."
          : "Zero-storage mode: nothing is saved on the board. Delete your /unlock message afterwards.");
}

// ---------------------------------------------------------------- PIN I/O
int ioLoadFails(void *, uint32_t *f) { return store::loadPinFails(*f) ? 0 : -1; }
int ioSaveFails(void *, uint32_t f) { return store::savePinFails(f) ? 0 : -1; }
int ioLoadBlob(void *, uint8_t *b) { return store::loadPinBlob(b) ? 0 : -1; }
int ioWipe(void *) { return store::erasePin() ? 0 : -1; }
void ioProgress(void *) {
  esp_task_wdt_reset();
  vTaskDelay(1);  // let the idle task and Wi-Fi run during PBKDF2
}

int64_t nextAttempt = 0;

void unlockWithPin(char *arg) {
  kw_guard_io io{nullptr, ioLoadFails, ioSaveFails, ioLoadBlob, ioWipe, ioProgress};
  static char secret[KW_PIN_SECRET_MAX + 1];
  size_t len = 0;
  uint32_t left = 0;
  if (!kw_pin_format_ok(arg)) {
    strcpy(reply, "PIN mode is ON. Send /unlock followed by your 4–6 digit PIN. "
                  "If you just sent your Mac password, delete that message now.");
    kw_wipe(arg, strlen(arg));
    return;
  }
  nextAttempt = esp_timer_get_time() / 1000 + UNLOCK_COOLDOWN_MS;
  state.actionAt = millis();
  publish();
  kw_guard_result r = kw_guard_unlock(&io, arg, secret, &len, &left);
  kw_wipe(arg, strlen(arg));
  switch (r) {
    case KW_GUARD_OK: {
      bool ok = typeUnlock(secret, len);
      kw_wipe(secret, sizeof secret);
      if (ok) {
        stamp(state.last, sizeof state.last, "%d/%m %H:%M");
        recordEvent("/unlock PIN typed");
        strcpy(reply, "PIN accepted. Password typed and Return pressed.");
      } else strcpy(reply, "PIN accepted, but USB was interrupted. Check the Mac.");
      break;
    }
    case KW_GUARD_WRONG:
      recordEvent("Wrong PIN");
      errorFlash();
      snprintf(reply, sizeof reply, "Wrong PIN. %lu attempt%s left before PIN unlock is wiped.",
               (unsigned long)left, left == 1 ? "" : "s");
      break;
    case KW_GUARD_WIPED:
      recordEvent("PIN wiped (5 fails)");
      errorFlash();
      strcpy(reply, "PIN unlock was wiped after 5 failed attempts. The encrypted password "
                    "has been erased and PIN mode is OFF. Re-enable it in the setup portal "
                    "(hold BOOT 3 s). Until then, /unlock <password> works in zero-storage mode.");
      break;
    case KW_GUARD_DISABLED:
      strcpy(reply, "PIN mode is OFF. Use /unlock <password>.");
      break;
    case KW_GUARD_BAD_FORMAT:
      strcpy(reply, "Send /unlock followed by your 4–6 digit PIN.");
      break;
    default:
      errorFlash();
      strcpy(reply, "Storage error: could not record the attempt, so nothing was tried.");
      break;
  }
  kw_wipe(secret, sizeof secret);
  publish();
}

void unlockWithPassword(char *password) {
  size_t length = strlen(password);
  if (!kw_secret_format_ok(password, length)) {
    strcpy(reply, "Use 1-64 printable US ASCII characters.");
  } else {
    nextAttempt = esp_timer_get_time() / 1000 + UNLOCK_COOLDOWN_MS;
    bool ok = typeUnlock(password, length);
    if (ok) {
      stamp(state.last, sizeof state.last, "%d/%m %H:%M");
      recordEvent("/unlock sent");
      strcpy(reply, "Keystrokes sent.");
    } else strcpy(reply, "USB interrupted. Check the Mac.");
    publish();
  }
  kw_wipe(password, length);
  strcat(reply, " Delete your password message from Telegram.");
}

bool handle(cJSON *msg) {
  cJSON *chat = field(msg, "chat");
  const char *type = stringValue(chat, "type");
  double allowed = double(settings.chatId);
  if (settings.chatId <= 0 || !type || strcmp(type, "private") ||
      number(chat, "id") != allowed || number(field(msg, "from"), "id") != allowed) {
    ++state.denied;
    errorFlash();
    return false;
  }
  double age = time(nullptr) - number(msg, "date");
  char *text = stringValue(msg, "text");
  if (!(age >= 0 && age <= 120) || !text) return false;
  char cmd[48]{};
  size_t n = strcspn(text, " ");
  if (!n || n >= sizeof cmd || text[0] != '/') return false;
  memcpy(cmd, text, n);
  if (char *at = strchr(cmd, '@')) *at = 0;
  char *arg = text + n + (text[n] == ' ');
  int64_t now = esp_timer_get_time() / 1000;

  if (!strcmp(cmd, "/status")) statusReply();
  else if (!strcmp(cmd, "/wake")) {
    if (!usbReady()) strcpy(reply, "USB keyboard not mounted.");
    else if (pressReturn()) {
      recordEvent("/wake OK");
      publish();
      strcpy(reply, "Wake sent (Return).");
    } else strcpy(reply, "USB interrupted. Check the Mac.");
  } else if (!strcmp(cmd, "/unlock")) {
    bool pin = store::hasPin();
    if (!usbReady()) strcpy(reply, "USB keyboard not mounted. Nothing was tried.");
    else if (now < nextAttempt) strcpy(reply, "Cooldown active. Try again in a few seconds.");
    else if (pin) unlockWithPin(arg);
    else unlockWithPassword(arg);
    if (!pin && !strstr(reply, "Delete your password"))
      strcat(reply, " Delete your password message from Telegram.");
    kw_wipe(arg, strlen(arg));
  } else helpReply();
  kw_wipe(cmd, sizeof cmd);
  return true;
}

void task(void *) {
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  int64_t offset = -1;
  unsigned backoff = 1;
  for (;;) {
    esp_task_wdt_reset();
    if (!WiFi.isConnected() || time(nullptr) < 1700000000) {
      state.online = false;
      publish();
      delay(1000);
      continue;
    }
    char query[128];
    snprintf(query, sizeof query,
             "{\"offset\":%lld,\"limit\":1,\"timeout\":%d,\"allowed_updates\":[\"message\"]}",
             (long long)offset, offset < 0 ? 0 : 20);
    cJSON *root = request("getUpdates", query);
    cJSON *list = field(root, "result");
    cJSON *item = cJSON_GetArrayItem(list, 0);
    bool ok = cJSON_IsArray(list);
    bool respond = false;
    if (ok && item) {
      double id = number(item, "update_id");
      ok = id >= 0 && id < 9007199254740991.0;
      if (ok) {
        // The first poll only drains what queued up while we were offline.
        bool drained = offset >= 0;
        offset = int64_t(id) + 1;
        if (drained && field(item, "message")) respond = handle(field(item, "message"));
      }
    } else if (ok && offset < 0) offset = 0;
    scrub(root);
    cJSON_Delete(root);
    esp_task_wdt_reset();
    if (respond) ok = sendReply();
    kw_wipe(reply, sizeof reply);
    state.online = ok;
    publish();
    if (!ok) {
      errorFlash();
      delay(backoff * 1000);
      backoff = min(30u, backoff * 2);
    } else backoff = 1;
  }
}

}  // namespace

namespace telegram {
void start() {
  body = (char *)ps_malloc(kCapacity);
  if (!body) body = (char *)malloc(kCapacity);
  if (!body) abort();
  if (xTaskCreate(task, "telegram", 16384, nullptr, 1, nullptr) != pdPASS) abort();
}
}  // namespace telegram
