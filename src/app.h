// KeyWake — state shared between the main loop, Telegram task and portal.
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <Arduino.h>

#include "store.h"

#ifndef KEYWAKE_VERSION
#define KEYWAKE_VERSION "2.1.0"
#endif
#ifndef UNLOCK_KEY_DELAY_MS
#define UNLOCK_KEY_DELAY_MS 35
#endif
#ifndef UNLOCK_COOLDOWN_MS
#define UNLOCK_COOLDOWN_MS 10000
#endif

#if HAS_DISPLAY
constexpr const char *kBoardName = "ATK ESP32-S3-BOX";
#else
constexpr const char *kBoardName = "ESP32-S3-Zero";
#endif
constexpr const char *kSetupSsid = "KeyWake-Setup";
constexpr uint8_t kBootPin = 0;

enum class Mode : uint8_t { Normal, Setup };
enum class Hold : uint8_t { None, Setup, Reset };

struct State {
  Mode mode;
  Hold hold;
  bool online, typing;
  uint32_t errorAt, denied, actionAt;
  char history[5][40], last[24];
  char banner[40];  // setup mode: Wi-Fi test progress
};

extern State state;
extern Settings settings;

void publish();
void errorFlash();
// Formats local time, or "Syncing" before NTP has set the clock.
void stamp(char *out, size_t size, const char *format);
// Adds a line to the recent-events list (newest first).
void recordEvent(const char *what);

// USB HID helpers (main.cpp). All return false if USB dropped mid-way.
bool usbReady();
bool typeUnlock(const char *secret, size_t len);  // Shift, wait, type, Return
bool pressReturn();

namespace telegram {
void start();  // spawns the polling task (normal mode)
}

namespace bemfa {
void start();  // spawns the Bemfa TCP task (normal mode)
}

namespace portal {
void begin(bool configured);
void loop();
}
