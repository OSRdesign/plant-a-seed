// Pins and settings of the CYD ESP32-2432S028. Two versions exist; the screen chip tells them apart:
//   one micro-USB port   ILI9341
//   two USB ports        ST7789
//
// The same firmware also runs on the Waveshare ESP32-S3-Touch-LCD-2.8 (same 320x240 layout): see board_touch28.h.
#pragma once
#ifdef BOARD_TOUCH28
#include "board_touch28.h"
#else
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <SD.h>
#include <SPI.h>

#define BOARD_ID "cyd"
#define HAS_LED 1
#define HAS_BATTERY 0
#define HAS_TILT 0
#define CARD SD
#define CARD_RETRY 5000

static const int W = 320, H = 240, TABS_H = 36, VIEW_H = H - TABS_H;
static const int SD_SCK = 18, SD_MISO = 19, SD_MOSI = 23, SD_CS = 5;
static const int BOOT_BUTTON = 0;
static const int LED_PINS[] = {4, 16, 17};  // RGB LED, active low

// Raw touch readings at screen x=20/299 and y=20/219 (rotation 1). The raw axes are swapped.
// The values are those of the one-USB board until Panel::start() finds the other one.
static int RAW_Y_AT_X20 = 3486, RAW_Y_AT_X299 = 382;
static int RAW_X_AT_Y20 = 3521, RAW_X_AT_Y219 = 574;

// Ask the screen chip for its ID, by hand, before the driver takes the pins.
static uint32_t readScreenId() {
  const int SCK = 14, MOSI = 13, MISO = 12, CS = 15, DC = 2;
  for (int pin : {SCK, MOSI, CS, DC}) pinMode(pin, OUTPUT);
  pinMode(MISO, INPUT);
  digitalWrite(SCK, LOW);
  digitalWrite(CS, LOW);
  digitalWrite(DC, LOW);
  auto clock = [&]() {
    digitalWrite(SCK, HIGH);
    delayMicroseconds(2);
  };
  auto rest = [&]() {
    digitalWrite(SCK, LOW);
    delayMicroseconds(2);
  };
  for (int i = 7; i >= 0; i--) {  // command 0x04, "read display ID"
    digitalWrite(MOSI, 0x04 >> i & 1);
    clock();
    rest();
  }
  digitalWrite(DC, HIGH);
  uint32_t id = 0;
  for (int i = 0; i < 25; i++) {  // one dummy bit, then three bytes
    clock();
    if (i) id = id << 1 | digitalRead(MISO);
    rest();
  }
  digitalWrite(CS, HIGH);
  return id;
}

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 ili;
  lgfx::Panel_ST7789 st;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;
  lgfx::Touch_XPT2046 touch;

  void configure(lgfx::Panel_LCD &panel) {
    auto b = bus.config();
    b.spi_host = HSPI_HOST;
    b.freq_write = 40000000;
    b.freq_read = 16000000;
    b.pin_sclk = 14;
    b.pin_mosi = 13;
    b.pin_miso = 12;
    b.pin_dc = 2;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 15;
    p.pin_rst = -1;
    p.panel_width = 240;
    p.panel_height = 320;
    p.rgb_order = twoUsb;  // after the reset below, this panel has red and blue the other way round
    panel.config(p);
    auto l = light.config();
    l.pin_bl = 21;
    light.config(l);
    panel.setLight(&light);
    auto t = touch.config();
    t.spi_host = -1;  // software SPI: both hardware buses are taken by screen and card
    t.pin_sclk = 25;
    t.pin_mosi = 32;
    t.pin_miso = 39;
    t.pin_cs = 33;
    t.pin_int = 36;
    t.bus_shared = false;
    t.freq = 1000000;
    touch.config(t);
    panel.setTouch(&touch);
    setPanel(&panel);
  }

  void command(uint8_t c, int data = -1) {
    startWrite();
    writeCommand(c);
    if (data >= 0) writeData(data);
    endWrite();
  }

 public:
  bool twoUsb = false;

  void start(int rotation) {
    uint32_t id = readScreenId();
    twoUsb = (id & 0xFFFF) == 0x81B3 || id == 0x858552;
    configure(twoUsb ? (lgfx::Panel_LCD &)st : (lgfx::Panel_LCD &)ili);
    init();
    setRotation(rotation);
    if (twoUsb) {
      // The usual ST7789 start-up settings draw stripes on this panel: go back to the chip's own.
      command(0x01);  // reset
      delay(150);
      command(0x11);  // wake
      delay(150);
      command(0x3A, 0x55);  // 16-bit colour
      setRotation(rotation);
      command(0x29);  // display on
      RAW_Y_AT_X20 = 3667;
      RAW_Y_AT_X299 = 598;
      RAW_X_AT_Y20 = 3489;
      RAW_X_AT_Y219 = 530;
    }
  }
};

static void boardBegin() {}
static void touchBegin() {}  // the screen driver starts the touch chip
static const char *boardScreen(Panel &p) { return p.twoUsb ? "st7789" : "ili9341"; }

static bool boardMountCard() {
  static SPIClass sdSpi(VSPI);
  static bool started = false;
  if (!started) {
    sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
    started = true;
  }
  bool ok = SD.begin(SD_CS, sdSpi, 20000000);  // never formats a card that fails to mount
  if (!ok) SD.end();
  return ok;
}

// Where the finger is, on the landscape screen the right way up (rotation 1).
static bool boardTouch(Panel &p, int &x, int &y) {
  lgfx::touch_point_t raw;
  if (!p.getTouchRaw(&raw, 1)) return false;
  x = 20 + (long)(RAW_Y_AT_X20 - raw.y) * 279 / (RAW_Y_AT_X20 - RAW_Y_AT_X299);
  y = 20 + (long)(RAW_X_AT_Y20 - raw.x) * 199 / (RAW_X_AT_Y20 - RAW_X_AT_Y219);
  return true;
}
#endif
