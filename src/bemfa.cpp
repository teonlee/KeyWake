// KeyWake — Bemfa (巴法云) TCP cloud trigger.
// bemfa.com:8344, plain WiFiClient. No extra library.
// SPDX-License-Identifier: Apache-2.0
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include "app.h"
#include "bemfa_parse.h"
#include "pin_crypto.h"

namespace {

WiFiClient client;
char line[384];
size_t lineLen = 0;
uint32_t lastRx = 0;
uint32_t lastPing = 0;
uint32_t lastConnectTry = 0;
bool subscribed = false;
int64_t nextAttempt = 0;
unsigned backoff = 1;

const char *topic() {
  return settings.bemfaTopic[0] ? settings.bemfaTopic : "keywake006";
}

void sendLine(const char *text) {
  if (!client.connected()) return;
  client.print(text);
  client.print("\r\n");
}

void subscribe() {
  char buf[180];
  snprintf(buf, sizeof buf, "cmd=1&uid=%s&topic=%s", settings.bemfaUid, topic());
  sendLine(buf);
  kw_wipe(buf, sizeof buf);
  subscribed = true;
  lastPing = millis();
}

void publishOff() {
  char buf[220];
  snprintf(buf, sizeof buf, "cmd=2&uid=%s&topic=%s&msg=off", settings.bemfaUid, topic());
  sendLine(buf);
  kw_wipe(buf, sizeof buf);
}

void drop() {
  client.stop();
  subscribed = false;
  lineLen = 0;
  state.online = false;
  publish();
}

void tryUnlock() {
  int64_t now = esp_timer_get_time() / 1000;
  if (now < nextAttempt) {
    recordEvent("Bemfa cooldown");
    publishOff();
    publish();
    return;
  }
  nextAttempt = now + UNLOCK_COOLDOWN_MS;
  if (!usbReady()) {
    recordEvent("Bemfa USB missing");
    errorFlash();
    publishOff();
    return;
  }
  size_t len = strlen(settings.bemfaSecret);
  if (!kw_secret_format_ok(settings.bemfaSecret, len)) {
    recordEvent("Bemfa no password");
    errorFlash();
    publishOff();
    return;
  }
  bool ok = typeUnlock(settings.bemfaSecret, len);
  if (ok) {
    stamp(state.last, sizeof state.last, "%d/%m %H:%M");
    recordEvent("Bemfa unlock typed");
  } else {
    recordEvent("Bemfa USB interrupted");
    errorFlash();
  }
  publishOff();
  publish();
}

void handleLine(char *text) {
  char msg[48];
  if (!kw_bemfa_msg(text, msg, sizeof msg)) return;
  if (kw_bemfa_is_trigger(msg, settings.bemfaKeyword)) tryUnlock();
  kw_wipe(msg, sizeof msg);
}

void readIncoming() {
  while (client.available()) {
    int c = client.read();
    if (c < 0) break;
    lastRx = millis();
    if (c == '\n') {
      line[lineLen] = 0;
      if (lineLen && line[lineLen - 1] == '\r') line[lineLen - 1] = 0;
      handleLine(line);
      kw_wipe(line, sizeof line);
      lineLen = 0;
    } else if (lineLen + 1 < sizeof line) {
      line[lineLen++] = (char)c;
    } else {
      lineLen = 0;
    }
  }
}

void connectBemfa() {
  lastConnectTry = millis();
  client.stop();
  subscribed = false;
  if (!client.connect("bemfa.com", 8344)) {
    state.online = false;
    publish();
    return;
  }
  subscribe();
  lastRx = millis();
  state.online = true;
  publish();
  backoff = 1;
}

void task(void *) {
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    esp_task_wdt_reset();
    if (!WiFi.isConnected()) {
      if (client.connected()) drop();
      state.online = false;
      publish();
      delay(500);
      continue;
    }
    if (!client.connected()) {
      state.online = false;
      uint32_t wait = backoff * 1000u;
      if (millis() - lastConnectTry >= wait) {
        connectBemfa();
        if (!client.connected()) backoff = backoff < 16 ? backoff * 2 : 16;
      }
      delay(200);
      continue;
    }
    if (!subscribed) subscribe();
    readIncoming();
    uint32_t now = millis();
    if (now - lastPing >= 50000) {
      sendLine("ping");
      lastPing = now;
    }
    if (!client.connected()) {
      state.online = false;
      subscribed = false;
      publish();
    }
    delay(40);
  }
}

}  // namespace

namespace bemfa {
void start() {
  if (xTaskCreate(task, "bemfa", 8192, nullptr, 1, nullptr) != pdPASS) abort();
}
}  // namespace bemfa
