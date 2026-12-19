// M5StickC Plus 1.1: the screen (ST7789 135x240 on SPI) and the AXP192 power chip, which feeds the screen and its
// backlight, charges the battery and switches the board off.
#pragma once
#include <Wire.h>

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panel;
  lgfx::Bus_SPI bus;

 public:
  Panel() {
    auto b = bus.config();
    b.spi_host = VSPI_HOST;
    b.freq_write = 27000000;
    b.pin_sclk = 13;
    b.pin_mosi = 15;
    b.pin_miso = -1;
    b.pin_dc = 23;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 5;
    p.pin_rst = 18;
    p.panel_width = 135;
    p.panel_height = 240;
    p.offset_x = 52;
    p.offset_y = 40;
    p.invert = true;
    p.rgb_order = false;
    p.readable = false;
    panel.config(p);
    setPanel(&panel);
  }
};

static const uint8_t AXP = 0x34;

static void axpWrite(uint8_t reg, uint8_t value) {
  Wire1.beginTransmission(AXP);
  Wire1.write(reg);
  Wire1.write(value);
  Wire1.endTransmission();
}

static uint8_t axpRead(uint8_t reg) {
  Wire1.beginTransmission(AXP);
  Wire1.write(reg);
  Wire1.endTransmission();
  Wire1.requestFrom((int)AXP, 1);
  return Wire1.available() ? Wire1.read() : 0;
}

// The settings M5Stack's own library uses on this board.
static void axpBegin() {
  Wire1.begin(21, 22, 400000);
  axpWrite(0x28, 0xCC);                  // screen logic (LDO3) and backlight (LDO2) at 3.0 V
  axpWrite(0x82, 0xFF);                  // measure everything
  axpWrite(0x33, 0xC0);                  // charge to 4.2 V at 100 mA
  axpWrite(0x12, axpRead(0x12) | 0x4D);  // DCDC1, LDO2, LDO3, EXTEN
  axpWrite(0x36, 0x0C);                  // power button: 128 ms on, 4 s off
  axpWrite(0x30, 0x80);                  // do not limit the USB current
  axpWrite(0x39, 0xFC);
  axpWrite(0x35, 0xA2);                  // charge the clock's little cell
}

// 0 low, 1 medium, 2 high; -1 off. The backlight is dimmed by its voltage.
static void axpBacklight(int level) {
  if (level < 0) {
    axpWrite(0x12, axpRead(0x12) & ~0x04);
    return;
  }
  static const uint8_t VOLT[] = {0x80, 0xA0, 0xC0};  // 2.6, 2.8, 3.0 V
  axpWrite(0x28, VOLT[level % 3] | 0x0C);
  axpWrite(0x12, axpRead(0x12) | 0x04);
}

static int axpBatteryMv() { return (axpRead(0x78) << 4 | (axpRead(0x79) & 0x0F)) * 11 / 10; }
static bool axpUsb() { return axpRead(0x00) & 0x20; }
static bool axpCharging() { return axpRead(0x01) & 0x40; }
static void axpPowerOff() { axpWrite(0x32, axpRead(0x32) | 0x80); }
