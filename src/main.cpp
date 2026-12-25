// KeyWake v2 — ESP32-S3 USB HID keyboard that wakes and unlocks a Mac
// (including the FileVault pre-boot login) on command from Telegram or Bemfa.
// SPDX-License-Identifier: Apache-2.0
//
// Boot flow:
//   * No saved Wi-Fi / bot token / chat id, or BOOT held 3 s -> setup mode:
//     open AP "KeyWake-Setup" + captive portal at http://192.168.4.1
//   * Otherwise normal mode: Wi-Fi STA, NTP, Telegram long polling.
//   * BOOT held 10 s in any mode -> factory reset (NVS cleared) -> setup.
#include <Arduino.h>
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "app.h"

#if HAS_DISPLAY
#include "dashboard.h"
#endif

State state{};
Settings settings{};
static QueueHandle_t updates;
static USBHIDKeyboard keyboard;

void publish() { xQueueOverwrite(updates, &state); }
void errorFlash() {
  state.errorAt = millis();
  publish();
}

void stamp(char *out, size_t size, const char *format) {
  time_t t = time(nullptr);
  tm local{};
  localtime_r(&t, &local);
  if (t < 1700000000) strlcpy(out, "Syncing", size);
  else strftime(out, size, format, &local);
}

void recordEvent(const char *what) {
  char when[20];
  stamp(when, sizeof when, "%d/%m %H:%M");
  memmove(state.history[1], state.history[0], sizeof(state.history[0]) * 4);
  snprintf(state.history[0], sizeof state.history[0], "%s %s", when, what);
}

// ------------------------------------------------------------------ USB HID
bool usbReady() { return bool(USB); }

bool pressReturn() {
  state.typing = true;
  state.actionAt = millis();
  publish();
  bool ok = usbReady() && keyboard.write(KEY_RETURN);
  keyboard.releaseAll();
  state.typing = false;
  publish();
  return ok;
}

bool typeUnlock(const char *secret, size_t len) {
  state.typing = true;
  state.actionAt = millis();
  publish();
  // A Shift tap wakes the display without typing anything.
  bool ok = usbReady() && keyboard.write(KEY_LEFT_SHIFT);
  delay(500);
  for (size_t i = 0; ok && i < len; ++i) {
    ok = usbReady() && keyboard.write(uint8_t(secret[i]));
    delay(UNLOCK_KEY_DELAY_MS);
  }
  ok = ok && usbReady() && keyboard.write(KEY_RETURN);
  keyboard.releaseAll();
  state.typing = false;
  publish();
  return ok;
}

// ------------------------------------------------------------- BOOT button
static Hold hold = Hold::None;

static void pollButton() {
  static bool down = false;
  static uint32_t pressedAt = 0;
  uint32_t now = millis();
  bool pressed = digitalRead(kBootPin) == LOW;
  if (pressed && !down) pressedAt = now;
  uint32_t held = pressed ? now - pressedAt : 0;
  if (pressed && held >= 10000) {
    hold = Hold::Reset;
#if HAS_DISPLAY
    display::dashboard(state, WiFi.isConnected(), hold);
#elif HAS_RGB_LED
    rgbLedWrite(21, 12, 0, 0);
#endif
    Serial.println("KeyWake: factory reset");
    store::factoryReset();
    delay(800);
    ESP.restart();
  }
  hold = pressed && held >= 3000 ? Hold::Setup : Hold::None;
  if (!pressed && down && now - pressedAt >= 3000) {
    // From normal mode: reboot into setup. From setup mode: reboot, which
    // leaves setup if the device is already configured.
    Serial.println("KeyWake: BOOT held, restarting");
    if (state.mode == Mode::Normal) store::requestSetup();
    delay(200);
    ESP.restart();
  }
  down = pressed;
}

// ----------------------------------------------------------------- RGB LED
#if HAS_RGB_LED
static void led(const State &v, bool connected, uint32_t now) {
  constexpr int pin = 21;
  // rgbLedWrite supersedes the deprecated neopixelWrite alias.
  if (hold == Hold::Setup) rgbLedWrite(pin, 6, 6, 6);
  else if (v.errorAt && now - v.errorAt < 500) rgbLedWrite(pin, 10, 0, 0);
  else if (v.typing || (v.actionAt && now - v.actionAt < 300)) rgbLedWrite(pin, 0, 6, 6);
  else if (v.mode == Mode::Setup) rgbLedWrite(pin, (now / 500) % 2 ? 10 : 0, (now / 500) % 2 ? 4 : 0, 0);
  else if (!connected) rgbLedWrite(pin, 0, 0, (now / 500) % 2 ? 8 : 0);
  else rgbLedWrite(pin, 0, v.online ? 5 : 0, 0);
}
#endif

// -------------------------------------------------------------------- main
void setup() {
  Serial.begin(115200);
  esp_task_wdt_config_t cfg{90000, 1, true};
  esp_err_t result = esp_task_wdt_reconfigure(&cfg);
  if (result == ESP_ERR_INVALID_STATE) result = esp_task_wdt_init(&cfg);
  ESP_ERROR_CHECK(result);
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));

  USB.productName("KeyWake");
  USB.manufacturerName("KeyWake");
  keyboard.begin(KeyboardLayout_en_US);
  USB.begin();
  pinMode(kBootPin, INPUT_PULLUP);

  updates = xQueueCreate(1, sizeof(State));
  if (!updates) abort();

  bool configured = store::load(settings);
  bool setupRequested = store::takeSetupRequest();
  state.mode = configured && !setupRequested ? Mode::Normal : Mode::Setup;
  Serial.printf("KeyWake %s on %s: %s mode\n", KEYWAKE_VERSION, kBoardName,
                state.mode == Mode::Setup ? "setup" : "normal");

#if HAS_DISPLAY
  display::init();
#endif

  WiFi.persistent(false);
  if (state.mode == Mode::Setup) {
    portal::begin(configured);
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.ssid, settings.wifiPass);
    configTzTime(settings.tz, "pool.ntp.org", "time.google.com");
    if (settings.trigger == Trigger::Bemfa) bemfa::start();
    else telegram::start();
  }
  publish();
}

void loop() {
  esp_task_wdt_reset();
  pollButton();
  uint32_t now = millis();
  bool setupMode = state.mode == Mode::Setup;
  if (setupMode) portal::loop();

  static State view{};
  if (setupMode) view = state;  // the loop task owns state in setup mode
  else xQueueReceive(updates, &view, 0);

  bool connected = WiFi.isConnected();
  static uint32_t retry = 0;
  if (!setupMode && !connected && now - retry >= 15000) {
    // Keep retrying forever; settings are never wiped for a bad network.
    retry = now;
    WiFi.reconnect();
  }

  static uint32_t drawn = 0;
  if (now - drawn >= (setupMode ? 250u : 100u)) {
    drawn = now;
#if HAS_DISPLAY
    display::dashboard(view, connected, hold);
#elif HAS_RGB_LED
    led(view, connected, now);
#endif
  }
  delay(setupMode ? 2 : 40);
}
