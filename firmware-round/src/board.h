// Waveshare ESP32-S3-Touch-LCD-1.28: round 240x240 GC9A01 screen on SPI; CST816S touch and QMI8658 motion sensor
// share one I2C bus (SDA 6, SCL 7); battery on GPIO1 through 200k/100k. Pins as in Waveshare's demo.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <SPIFFS.h>
#include <Wire.h>
#include <esp_sleep.h>

#define BOARD_ID "round128"
#define CARD SPIFFS  // the board has no card slot: nothing is written there (sdOk stays false)

static const int W = 240, H = 240, VIEW_H = 240;
static const int BOOT_BUTTON = 0;
static const int TOUCH_INT = 5, TOUCH_RST = 13, BACKLIGHT = 2, BATTERY_ADC = 1;

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 panel;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;

 public:
  void start(int rotation) {
    auto b = bus.config();
    b.spi_host = SPI2_HOST;
    b.freq_write = 40000000;
    b.pin_sclk = 10;
    b.pin_mosi = 11;
    b.pin_miso = -1;
    b.pin_dc = 8;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 9;
    p.pin_rst = 14;
    p.panel_width = 240;
    p.panel_height = 240;
    p.invert = true;  // an IPS panel
    p.readable = false;
    panel.config(p);
    auto l = light.config();
    l.pin_bl = BACKLIGHT;
    l.freq = 20000;
    light.config(l);
    panel.setLight(&light);
    setPanel(&panel);
    init();
    setRotation(rotation);
  }
};

// ---------------------------------------------------------------- touch (CST816S)

static const uint8_t CST816 = 0x15;
static bool touchSeen = false;

static void touchBegin() {
  Wire.begin(6, 7, 400000);
  pinMode(TOUCH_INT, INPUT_PULLUP);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(20);
  digitalWrite(TOUCH_RST, HIGH);
  delay(100);
  Wire.beginTransmission(CST816);  // no automatic sleep: asleep it does not answer until touched again
  Wire.write(0xFE);
  Wire.write(0x01);
  touchSeen = Wire.endTransmission() == 0;
}

// Where the finger is, in the panel's own coordinates. False when there is none.
static bool boardTouch(int &x, int &y) {
  Wire.beginTransmission(CST816);
  Wire.write(0x02);  // finger count, then X and Y
  if (Wire.endTransmission(false) || (int)Wire.requestFrom((int)CST816, 5) != 5) return false;
  uint8_t d[5];
  for (int i = 0; i < 5; i++) d[i] = Wire.read();
  if ((d[0] & 0x0F) != 1) return false;
  touchSeen = true;
  x = (d[1] & 0x0F) << 8 | d[2];
  y = (d[3] & 0x0F) << 8 | d[4];
  return x < 240 && y < 240;
}

// ---------------------------------------------------------------- motion sensor (QMI8658)

static uint8_t imu = 0;  // its address, 0 if none answered

static void imuWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(imu);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

static bool imuRead(uint8_t reg, uint8_t *to, int length) {
  Wire.beginTransmission(imu);
  Wire.write(reg);
  if (Wire.endTransmission(false) || (int)Wire.requestFrom((int)imu, length) != length) return false;
  for (int i = 0; i < length; i++) to[i] = Wire.read();
  return true;
}

static void tiltBegin() {
  for (uint8_t address : {0x6B, 0x6A}) {
    imu = address;
    uint8_t id = 0;
    if (imuRead(0x00, &id, 1) && id == 0x05) {
      imuWrite(0x60, 0xB0);  // reset
      delay(30);
      imuWrite(0x02, 0x40);  // read several registers in one go
      imuWrite(0x03, 0x06);  // +-2 g, 125 readings a second
      imuWrite(0x08, 0x01);  // accelerometer on
      return;
    }
  }
  imu = 0;
}

// Gravity along the sensor's three axes, in thousandths of g.
static bool boardTilt(int &x, int &y, int &z) {
  uint8_t d[6];
  if (!imu || !imuRead(0x35, d, 6)) return false;
  x = (int16_t)(d[0] | d[1] << 8) * 1000 / 16384;
  y = (int16_t)(d[2] | d[3] << 8) * 1000 / 16384;
  z = (int16_t)(d[4] | d[5] << 8) * 1000 / 16384;
  return true;
}

// ---------------------------------------------------------------- power

static int boardBatteryMv() {
  long sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BATTERY_ADC);
  return (int)(sum / 16 * 3);
}

// The serial chip cannot say whether a computer is there: the computer speaking does.
static uint32_t cableHeardAt = 0;
static bool boardUsbHost() { return cableHeardAt && (int32_t)(millis() - cableHeardAt) < 12000; }

// Off: deep sleep with the screen dark. The BOOT or RESET button starts it again.
static void boardPowerDown() {
  while (digitalRead(BOOT_BUTTON) == LOW) delay(20);
  delay(100);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BUTTON, 0);
  esp_deep_sleep_start();
}
