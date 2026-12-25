// KeyWake — 320x240 ST7789 status screen for the ATK ESP32-S3-BOX.
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <Wire.h>
#include <WiFi.h>
#include <esp_lcd_io_i80.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>

#include "app.h"
#include "font.h"

namespace display {

constexpr uint16_t kAccent = 0x67ff;  // header text
constexpr uint16_t kText = 0xe71e;
constexpr uint16_t kWarn = 0xfd20;
constexpr uint16_t kError = 0xf8a3;
constexpr uint16_t kOk = 0x6ff0;

static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t done;
static DMA_ATTR uint16_t pixels[20][320];

static bool IRAM_ATTR transferred(esp_lcd_panel_io_handle_t,
                                  esp_lcd_panel_io_event_data_t *, void *) {
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(done, &wake);
  return wake == pdTRUE;
}

static void expander(uint8_t reg, uint8_t clear, uint8_t set) {
  Wire.beginTransmission(0x20);
  Wire.write(reg);
  if (Wire.endTransmission(false) || Wire.requestFrom(0x20, 1) != 1) abort();
  uint8_t value = (Wire.read() & ~clear) | set;
  Wire.beginTransmission(0x20);
  Wire.write(reg);
  Wire.write(value);
  if (Wire.endTransmission()) abort();
}

static void init() {
  Wire.begin(48, 45);
  expander(2, 0xa0, 0);
  expander(6, 0xa0, 0x18);
  pinMode(41, OUTPUT);
  digitalWrite(41, HIGH);
  gpio_pullup_en(GPIO_NUM_41);
  done = xSemaphoreCreateBinary();
  if (!done) abort();
  esp_lcd_i80_bus_config_t bus{};
  bus.dc_gpio_num = GPIO_NUM_2;
  bus.wr_gpio_num = GPIO_NUM_42;
  bus.clk_src = LCD_CLK_SRC_DEFAULT;
  bus.bus_width = 8;
  bus.max_transfer_bytes = sizeof pixels;
  const int pins[] = {40, 39, 38, 12, 11, 10, 9, 46};
  for (int i = 0; i < 8; ++i) bus.data_gpio_nums[i] = gpio_num_t(pins[i]);
  esp_lcd_i80_bus_handle_t handle;
  ESP_ERROR_CHECK(esp_lcd_new_i80_bus(&bus, &handle));
  esp_lcd_panel_io_i80_config_t io{};
  io.cs_gpio_num = GPIO_NUM_1;
  io.pclk_hz = 10000000;
  io.trans_queue_depth = 1;
  io.on_color_trans_done = transferred;
  io.lcd_cmd_bits = io.lcd_param_bits = 8;
  io.dc_levels.dc_data_level = 1;
  io.dc_levels.dc_dummy_level = 1;
  io.flags.swap_color_bytes = 1;
  esp_lcd_panel_io_handle_t link;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_i80(handle, &io, &link));
  esp_lcd_panel_dev_config_t cfg{};
  cfg.reset_gpio_num = GPIO_NUM_NC;
  cfg.bits_per_pixel = 16;
  ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(link, &cfg, &panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, true));
  ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, true));
  ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
  ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
  expander(2, 0x20, 0x80);
}

// Draws one 20 px text row; skips the transfer if nothing changed.
static void row(int index, const char *text, uint16_t color = kText) {
  static char previous[12][40];
  static uint16_t previousColor[12];
  static bool painted[12];
  if (painted[index] && previousColor[index] == color &&
      !strcmp(previous[index], text))
    return;
  strlcpy(previous[index], text, 40);
  previousColor[index] = color;
  painted[index] = true;
  for (auto &line : pixels)
    for (auto &pixel : line) pixel = index == 0 || index == 6 ? 0x1168 : 0x0843;
  for (int i = 0; text[i] && i < 39; ++i) {
    unsigned char c = text[i];
    auto glyph = glyphs[(c >= 32 && c <= 126 ? c : '?') - 32];
    for (int y = 0; y < 17; ++y)
      for (int x = 0; x < 8; ++x)
        if (glyph[y] & (1 << x)) pixels[y + 1][4 + i * 8 + x] = color;
  }
  ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, index * 20, 320,
                                            index * 20 + 20, pixels));
  if (!xSemaphoreTake(done, pdMS_TO_TICKS(500))) abort();
}

static void holdRow(Hold hold) {
  if (hold == Hold::Reset) row(11, "Factory reset...", kError);
  else if (hold == Hold::Setup) row(11, "Release: setup  10 s: reset", kWarn);
}

static void setupScreen(const State &s, Hold hold) {
  row(0, "KeyWake  Setup", kAccent);
  row(1, "");
  row(2, "1. On your phone, join Wi-Fi");
  row(3, "   KeyWake-Setup", kOk);
  row(4, "2. Open http://192.168.4.1");
  row(5, usbReady() ? "USB HID    Ready" : "USB HID    Not mounted");
  row(6, "Status", kAccent);
  row(7, s.banner[0] ? s.banner : "Waiting for settings");
  row(8, "");
  row(9, "");
  row(10, "");
  if (hold != Hold::None) holdRow(hold);
  else row(11, "Hold BOOT 10 s: factory reset");
}

static void dashboard(const State &s, bool wifi, Hold hold) {
  if (s.mode == Mode::Setup) return setupScreen(s, hold);
  char line[40];
  row(0, "KeyWake", kAccent);
  stamp(line, sizeof line, "%d/%m  %H:%M:%S");
  row(1, line);
  snprintf(line, sizeof line, "Wi-Fi  %.32s",
           wifi ? WiFi.SSID().c_str() : "Connecting");
  row(2, line);
  snprintf(line, sizeof line, "%s   %d dBm",
           WiFi.localIP().toString().c_str(), int(WiFi.RSSI()));
  row(3, wifi ? line : "");
  const char *link = settings.trigger == Trigger::Bemfa ? "Bemfa" : "Telegram";
  snprintf(line, sizeof line, "%-9s  %s", link, wifi && s.online ? "Listening" : "Reconnecting");
  row(4, line);
  row(5, usbReady() ? "USB HID    Ready" : "USB HID    Not mounted");
  row(6, "Recent activity", kAccent);
  for (int i = 0; i < 4; ++i) row(7 + i, s.history[i]);
  if (hold != Hold::None) holdRow(hold);
  else row(11, s.history[4]);
}

}  // namespace display
