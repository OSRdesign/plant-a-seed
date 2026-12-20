// Waveshare RP2040-Touch-LCD-1.28: round 240x240 GC9A01 screen on SPI1; CST816S touch and QMI8658 motion sensor share
// I2C1 (SDA 6, SCL 7); the supply rail (VSYS) on GPIO29 through 200k/100k. Pins as in Waveshare's demo and schematic.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <Wire.h>
#include <tusb.h>

#define BOARD_ID "rp2040-128"

static const int W = 240, H = 240, VIEW_H = 240;
static const int TOUCH_INT = 21, TOUCH_RST = 22, BACKLIGHT = 25, BATTERY_ADC = 29;
static const int BATTERY_FACTOR = 3;  // on USB this reads the cable's power, not the battery's

static inline uint32_t esp_random() { return rp2040.hwrand32(); }  // zen.h asks for it by this name

class Backlight : public lgfx::ILight {
 public:
  bool init(uint8_t brightness) override {
    pinMode(BACKLIGHT, OUTPUT);
    analogWriteFreq(20000);
    setBrightness(brightness);
    return true;
  }
  void setBrightness(uint8_t brightness) override { analogWrite(BACKLIGHT, brightness); }  // range 0..255
};

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 panel;
  lgfx::Bus_SPI bus;
  Backlight light;

 public:
  void start(int rotation) {
    auto b = bus.config();
    b.spi_host = 1;
    b.freq_write = 40000000;
    b.pin_sclk = 10;
    b.pin_mosi = 11;
    b.pin_miso = -1;
    b.pin_dc = 8;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 9;
    p.pin_rst = 13;
    p.panel_width = 240;
    p.panel_height = 240;
    p.invert = true;  // an IPS panel
    p.readable = false;
    panel.config(p);
    panel.setLight(&light);
    setPanel(&panel);
    init();
    setRotation(rotation);
  }
};

// ---------------------------------------------------------------- touch (CST816S)

static const uint8_t CST816 = 0x15;
static bool touchSeen = false;
static const int SDA_PIN = 6, SCL_PIN = 7;
static unsigned busResets = 0;

// A chip left in the middle of a transfer holds SDA low and nothing gets through: clock it out, then a stop.
static void busFree() {
  pinMode(SDA_PIN, INPUT_PULLUP);
  pinMode(SCL_PIN, INPUT_PULLUP);
  delayMicroseconds(10);
  for (int i = 0; i < 18 && digitalRead(SDA_PIN) == LOW; i++) {
    pinMode(SCL_PIN, OUTPUT);
    digitalWrite(SCL_PIN, LOW);
    delayMicroseconds(5);
    pinMode(SCL_PIN, INPUT_PULLUP);
    delayMicroseconds(5);
  }
  pinMode(SDA_PIN, OUTPUT);  // stop: SDA rises while SCL is high
  digitalWrite(SDA_PIN, LOW);
  delayMicroseconds(5);
  pinMode(SDA_PIN, INPUT_PULLUP);
  delayMicroseconds(5);
}

static void busBegin() {
  busFree();
  Wire1.setSDA(SDA_PIN);
  Wire1.setSCL(SCL_PIN);
  Wire1.begin();
  Wire1.setClock(100000);       // the board has no pull-up resistors of its own on these two lines
  Wire1.setTimeout(5, true);    // the default waits a whole second, and the screen stands still meanwhile
}

// After a failed transfer: start the bus again if it is stuck, at most twice a second.
static void busCheck() {
  static uint32_t last = 0;
  if (!Wire1.getTimeoutFlag() && digitalRead(SDA_PIN) == HIGH) return;
  Wire1.clearTimeoutFlag();
  if (millis() - last < 500) return;
  last = millis();
  busResets++;
  Wire1.end();
  busBegin();
}

static void touchBegin() {
  busBegin();
  pinMode(TOUCH_INT, INPUT_PULLUP);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(20);
  digitalWrite(TOUCH_RST, HIGH);
  delay(100);
  Wire1.beginTransmission(CST816);  // no automatic sleep: asleep it does not answer until touched again
  Wire1.write(0xFE);
  Wire1.write(0x01);
  touchSeen = Wire1.endTransmission() == 0;
}

// Where the finger is, in the panel's own coordinates. False when there is none.
static bool boardTouch(int &x, int &y) {
  Wire1.beginTransmission(CST816);
  Wire1.write(0x02);  // finger count, then X and Y
  if (Wire1.endTransmission(false) || (int)Wire1.requestFrom((int)CST816, 5) != 5) {
    busCheck();
    return false;
  }
  uint8_t d[5];
  for (int i = 0; i < 5; i++) d[i] = Wire1.read();
  if ((d[0] & 0x0F) != 1) return false;
  touchSeen = true;
  x = (d[1] & 0x0F) << 8 | d[2];
  y = (d[3] & 0x0F) << 8 | d[4];
  return x < 240 && y < 240;
}

// ---------------------------------------------------------------- motion sensor (QMI8658)

static uint8_t imu = 0;  // its address, 0 if none answered

static void imuWrite(uint8_t reg, uint8_t value) {
  Wire1.beginTransmission(imu);
  Wire1.write(reg);
  Wire1.write(value);
  Wire1.endTransmission();
}

static bool imuRead(uint8_t reg, uint8_t *to, int length) {
  Wire1.beginTransmission(imu);
  Wire1.write(reg);
  if (Wire1.endTransmission(false) || (int)Wire1.requestFrom((int)imu, length) != length) {
    busCheck();
    return false;
  }
  for (int i = 0; i < length; i++) to[i] = Wire1.read();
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
  analogReadResolution(12);
  long sum = 0;
  for (int i = 0; i < 16; i++) sum += analogRead(BATTERY_ADC);
  return (int)(sum / 16 * 3300 / 4095 * BATTERY_FACTOR);
}

// The chip's own USB: a computer is there when it has set the device up and is not asleep.
static bool boardUsbHost() { return tud_mounted() && !tud_suspended(); }

// Off: the screen stays dark until it is touched (the chip keeps running, there is no power key).
static void boardPowerDown() {
  int x, y;
  while (boardTouch(x, y)) delay(50);
  while (!boardTouch(x, y)) delay(100);
  rp2040.reboot();
}
