#include <Arduino.h>
#include <FS.h>
#include <HTTPClient.h>
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cJSON.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include "config.h"
#ifndef UNLOCK_KEY_DELAY_MS
#define UNLOCK_KEY_DELAY_MS 35
#endif
#ifndef UNLOCK_COOLDOWN_MS
#define UNLOCK_COOLDOWN_MS 10000
#endif
#ifndef TZ
#define TZ "MYT-8"
#endif

#if HAS_DISPLAY
#include <Wire.h>
constexpr auto boardName = "ATK ESP32-S3 BOX";
#else
constexpr auto boardName = "ESP32-S3 Zero";
#endif
constexpr auto version = "1.0.0";
USBHIDKeyboard keyboard;
struct State {
  bool online, typing;
  uint32_t errorAt, denied, actionAt;
  char history[5][40], last[24];
};
static State state{};
static QueueHandle_t updates;
static void publish() { xQueueOverwrite(updates, &state); }
static void errorFlash() { state.errorAt = millis(); publish(); }
static void stamp(char *out, size_t size, const char *format) {
  time_t t = time(nullptr);
  tm local{};
  localtime_r(&t, &local);
  if (t < 1700000000) strlcpy(out, "Syncing", size);
  else strftime(out, size, format, &local);
}
static void record(bool unlock) {
  char when[20];
  stamp(when, sizeof when, "%d/%m %H:%M");
  if (unlock) strlcpy(state.last, when, sizeof state.last);
  memmove(state.history[1], state.history[0], sizeof(state.history[0])*4);
  snprintf(state.history[0], sizeof state.history[0], "%s %s", when,
           unlock ? "/unlock sent" : "/wake OK");
}
static void wipe(void *data, size_t n) {
  volatile uint8_t *p = static_cast<uint8_t *>(data);
  while (n--) *p++ = 0;
}
static void scrub(cJSON *node) {
  for (; node; node = node->next) {
    if (node->valuestring) wipe(node->valuestring, strlen(node->valuestring));
    scrub(node->child);
  }
}
static cJSON *field(cJSON *obj, const char *key) {
  return cJSON_GetObjectItemCaseSensitive(obj, key);
}
static double number(cJSON *obj, const char *key) {
  return cJSON_GetNumberValue(field(obj, key));
}
static char *stringValue(cJSON *obj, const char *key) {
  return cJSON_GetStringValue(field(obj, key));
}

// One update per request. Keep the response out of the task stack.
constexpr size_t capacity = 65536;
static char *body;
static cJSON *request(const char *method, const char *payload) {
  WiFiClientSecure tls;
  tls.useBuiltinCACertBundle();
  tls.setHandshakeTimeout(10);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(8000);
  http.setTimeout(30000);
  if (!http.begin(tls, String("https://api.telegram.org/bot") + TELEGRAM_BOT_TOKEN + "/" + method))
    return nullptr;
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(String(payload));
  int len = http.getSize();
  cJSON *root = nullptr;
  if (code == 200 && len > 0 && len < int(capacity)) {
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
    wipe(body, len + 1);
  }
  http.end();
  if (cJSON_IsTrue(field(root, "ok"))) return root;
  scrub(root);
  cJSON_Delete(root);
  return nullptr;
}
static char reply[768];
static bool sendReply() {
  cJSON *msg = cJSON_CreateObject();
  cJSON_AddNumberToObject(msg, "chat_id", ALLOWED_CHAT_ID);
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
static void statusReply() {
  char now[32];
  stamp(now, sizeof now, "%d/%m %H:%M:%S");
  snprintf(reply, sizeof reply,
    "%s v%s\nWi-Fi %s %s %d dBm\nUptime %lld s\n%s MYT\nUSB HID %s\nLast unlock %s\nUnauthorized %lu\n%s\n%s\n%s\n%s\n%s",
    boardName, version, WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
    int(WiFi.RSSI()), (long long)(esp_timer_get_time()/1000000), now,
    USB ? "Ready" : "Not mounted", *state.last ? state.last : "never",
    (unsigned long)state.denied, state.history[0], state.history[1], state.history[2],
    state.history[3], state.history[4]);
}
static bool handle(cJSON *msg) {
  cJSON *chat = field(msg, "chat");
  const char *type = stringValue(chat, "type");
  if (ALLOWED_CHAT_ID <= 0 || !type || strcmp(type, "private") ||
      number(chat, "id") != ALLOWED_CHAT_ID ||
      number(field(msg, "from"), "id") != ALLOWED_CHAT_ID) {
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
  bool unlock = !strcmp(cmd, "/unlock");
  if (!strcmp(cmd, "/status")) statusReply();
  else if (!unlock && strcmp(cmd, "/wake"))
    strcpy(reply, "/status\n/wake\n/unlock <password>\n/help");
  else {
    char *password = text + n + (text[n] == ' ');
    size_t length = strlen(password);
    bool valid = length && length <= 64;
    for (size_t i = 0; valid && i < length; ++i)
      valid = password[i] >= 32 && password[i] <= 126;
    static int64_t nextAttempt = 0;
    int64_t now = esp_timer_get_time()/1000;
    if (unlock && !valid) strcpy(reply, "Use 1-64 printable US ASCII characters.");
    else if (unlock && now < nextAttempt) strcpy(reply, "Cooldown active. Try again later.");
    else if (!USB) strcpy(reply, "USB keyboard not mounted.");
    else {
      state.typing = true;
      state.actionAt = millis();
      publish();
      bool ok = true;
      if (unlock) {
        nextAttempt = now + UNLOCK_COOLDOWN_MS;
        ok = keyboard.write(KEY_LEFT_SHIFT);
        delay(500);
        for (size_t i = 0; ok && i < length; ++i) {
          ok = USB && keyboard.write(password[i]);
          delay(UNLOCK_KEY_DELAY_MS);
        }
        wipe(password, length);
      }
      ok = ok && USB && keyboard.write(KEY_RETURN);
      keyboard.releaseAll();
      state.typing = false;
      if (ok) {
        record(unlock);
        strcpy(reply, unlock ? "Keystrokes sent." : "Wake sent.");
      } else strcpy(reply, "USB interrupted. Check the Mac.");
      publish();
    }
    if (unlock) strcat(reply, " Delete your password message from Telegram.");
  }
  wipe(cmd, sizeof cmd);
  return true;
}
static void telegram(void *) {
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
        bool drained = offset >= 0;
        offset = int64_t(id) + 1;
        if (drained && field(item, "message")) respond = handle(field(item, "message"));
      }
    } else if (ok && offset < 0) offset = 0;
    scrub(root);
    cJSON_Delete(root);
    esp_task_wdt_reset();
    if (respond) ok = sendReply();
    state.online = ok;
    publish();
    if (!ok) {
      errorFlash();
      delay(backoff * 1000);
      backoff = min(30u, backoff * 2);
    } else backoff = 1;
  }
}

#if HAS_DISPLAY
#include "dashboard.h"
#endif
void setup() {
  Serial.begin(115200);
  esp_task_wdt_config_t cfg{90000, 1, true};
  esp_err_t result = esp_task_wdt_reconfigure(&cfg);
  if (result == ESP_ERR_INVALID_STATE) result = esp_task_wdt_init(&cfg);
  ESP_ERROR_CHECK(result);
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  USB.productName("Mac mini Unlocker");
  USB.manufacturerName("Mac mini Unlocker");
  keyboard.begin(KeyboardLayout_en_US);
  USB.begin();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTzTime(TZ, "pool.ntp.org", "time.google.com");
#if HAS_DISPLAY
  initDisplay();
#endif
  body = (char *)ps_malloc(capacity);
  updates = xQueueCreate(1, sizeof(State));
  if (!body || !updates) abort();
  if (xTaskCreate(telegram, "telegram", 16384, nullptr, 1, nullptr) != pdPASS) abort();
}
void loop() {
  esp_task_wdt_reset();
  static State view{};
  xQueueReceive(updates, &view, 0);
  static uint32_t retry = 0;
  uint32_t now = millis();
  bool connected = WiFi.isConnected();
  if (!connected && now - retry >= 15000) {
    retry = now;
    WiFi.reconnect();
  }
#if HAS_DISPLAY
  dashboard(view, connected);
  delay(500);
#elif HAS_RGB_LED
  // rgbLedWrite supersedes the deprecated neopixelWrite alias.
  if (view.errorAt && now - view.errorAt < 500) rgbLedWrite(21, 10, 0, 0);
  else if (view.typing || (view.actionAt && now - view.actionAt < 300)) rgbLedWrite(21, 0, 6, 6);
  else if (!connected) rgbLedWrite(21, 0, 0, (now/500)%2 ? 8 : 0);
  else rgbLedWrite(21, 0, view.online ? 5 : 0, 0);
  delay(40);
#endif
}
