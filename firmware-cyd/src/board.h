// Pins and settings of the CYD ESP32-2432S028 with one micro-USB port.
// The two-USB version usually has a different screen controller: test it before using this.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 panel;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;
  lgfx::Touch_XPT2046 touch;

 public:
  Panel() {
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
};

static const int W = 320, H = 240, TABS_H = 36, VIEW_H = H - TABS_H;
static const int SD_SCK = 18, SD_MISO = 19, SD_MOSI = 23, SD_CS = 5;
static const int BOOT_BUTTON = 0;
static const int LED_PINS[] = {4, 16, 17};  // RGB LED, active low

// Raw touch readings at screen x=20/299 and y=20/219 (rotation 1). The raw axes are swapped.
static const int RAW_Y_AT_X20 = 3486, RAW_Y_AT_X299 = 382;
static const int RAW_X_AT_Y20 = 3521, RAW_X_AT_Y219 = 574;
