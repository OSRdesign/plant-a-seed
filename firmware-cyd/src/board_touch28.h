// Pins and settings of the Waveshare ESP32-S3-Touch-LCD-2.8 (V1 and V2). Included by board.h.
// ESP32-S3R8, ST7789 240x320, capacitive touch (CST328 on V1, CST3530 on V2), SD card on a 1-bit SDMMC bus.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <SD_MMC.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <soc/usb_serial_jtag_struct.h>

#define BOARD_ID "touch28"
#define HAS_LED 0
#define HAS_BATTERY 1
#define HAS_TILT 1
#define CARD SD_MMC
#define CARD_RETRY 0  // no card-detect pin, and a failed try stalls for 0.3 s: look at start-up only

static const int W = 320, H = 240, TABS_H = 36, VIEW_H = H - TABS_H;
static const int BOOT_BUTTON = 0;
static const int POWER_KEY = 6, POWER_HOLD = 7;  // key reads low when pressed; hold keeps the battery connected
static const int TOUCH_SDA = 1, TOUCH_SCL = 3, TOUCH_RST = 2;
static const uint8_t CST328 = 0x1A, CST3530 = 0x58;

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panel;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;

  // Voltages and gamma for this glass, from Waveshare's demo. With the library's own, dark colours come out washed.
  void tune() {
    static const uint8_t list[] = {  // command, number of bytes, the bytes
        0xB2, 5, 0x0C, 0x0C, 0x00, 0x33, 0x33,
        0xB7, 1, 0x75,
        0xBB, 1, 0x1A,
        0xC0, 1, 0x2C,
        0xC2, 2, 0x01, 0xFF,
        0xC3, 1, 0x13,
        0xC4, 1, 0x20,
        0xC6, 1, 0x0F,
        0xD0, 2, 0xA4, 0xA1,
        0xD6, 1, 0xA1,
        0xE0, 14, 0xD0, 0x0D, 0x14, 0x0D, 0x0D, 0x09, 0x38, 0x44, 0x4E, 0x3A, 0x17, 0x18, 0x2F, 0x30,
        0xE1, 14, 0xD0, 0x09, 0x0F, 0x08, 0x07, 0x14, 0x37, 0x44, 0x4D, 0x38, 0x15, 0x16, 0x2C, 0x2E};
    startWrite();
    for (size_t i = 0; i < sizeof(list); i += 2 + list[i + 1]) {
      writeCommand(list[i]);
      for (int k = 0; k < list[i + 1]; k++) writeData(list[i + 2 + k]);
    }
    endWrite();
  }

 public:
  void start(int rotation) {
    auto b = bus.config();
    b.spi_host = SPI2_HOST;
    b.freq_write = 40000000;
    b.freq_read = 16000000;
    b.pin_sclk = 40;
    b.pin_mosi = 45;
    b.pin_miso = -1;
    b.pin_dc = 41;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 42;
    p.pin_rst = 39;
    p.panel_width = 240;
    p.panel_height = 320;
    p.invert = true;  // an IPS panel
    p.rgb_order = true;  // red and blue are wired the other way round
    p.readable = false;
    panel.config(p);
    auto l = light.config();
    l.pin_bl = 5;
    l.freq = 20000;
    light.config(l);
    panel.setLight(&light);
    setPanel(&panel);
    init();
    tune();
    setRotation(rotation);
  }
};

// ---------------------------------------------------------------- touch

static uint8_t touchChip = 0;  // the address that answered

static bool touchProbe(uint8_t address) {
  Wire1.beginTransmission(address);
  return Wire1.endTransmission() == 0;
}

// Write the register address (and nothing or one byte), then read `length` bytes.
static bool touchRead(const uint8_t *reg, int regLength, uint8_t *to, int length, bool stop) {
  Wire1.beginTransmission(touchChip);
  Wire1.write(reg, regLength);
  if (Wire1.endTransmission(stop)) return false;
  if ((int)Wire1.requestFrom((int)touchChip, length) != length) return false;
  for (int i = 0; i < length; i++) to[i] = Wire1.read();
  return true;
}

static void touchWrite(const uint8_t *bytes, int length) {
  Wire1.beginTransmission(touchChip);
  Wire1.write(bytes, length);
  Wire1.endTransmission();
}

static void touchBegin() {
  Wire1.begin(TOUCH_SDA, TOUCH_SCL, 400000);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(100);
  digitalWrite(TOUCH_RST, HIGH);
  delay(500);
  if (touchProbe(CST328)) {
    touchChip = CST328;
    const uint8_t normal[] = {0xD1, 0x09};  // report mode
    touchWrite(normal, 2);
  } else if (touchProbe(CST3530)) {
    touchChip = CST3530;
  }
}

// One fresh report from the chip, in its own portrait coordinates (240x320). False if it has none.
static bool touchReport(int &tx, int &ty) {
  uint8_t d[9];
  if (touchChip == CST328) {
    const uint8_t count[] = {0xD0, 0x05}, points[] = {0xD0, 0x00}, clear[] = {0xD0, 0x05, 0};
    if (!touchRead(count, 2, d, 1, true)) return false;
    int n = d[0] & 0x0F;
    bool ok = n >= 1 && n <= 5 && touchRead(points, 2, d, 4, true);
    if (ok) {
      tx = d[1] << 4 | d[3] >> 4;
      ty = d[2] << 4 | (d[3] & 0x0F);
    }
    touchWrite(clear, 3);
    return ok;
  }
  if (touchChip == CST3530) {
    const uint8_t data[] = {0xD0, 0x07, 0x00, 0x00}, done[] = {0xD0, 0x00, 0x02, 0xAB};
    if (!touchRead(data, 4, d, 9, false)) return false;
    int n = d[3] & 0x0F;
    bool ok = n >= 1 && n <= 5 && (d[8] & 0xF0);
    if (ok) {
      tx = (d[7] & 0x0F) << 8 | d[4];
      ty = (d[7] & 0xF0) << 4 | d[5];
    }
    touchWrite(done, 4);
    return ok;
  }
  return false;
}

static int touchRawX = -1, touchRawY = -1;  // the last report, for tests

// Where the finger is, on the landscape screen the right way up (rotation 1).
static bool boardTouch(Panel &, int &x, int &y) {
  static uint32_t at = 0;
  int tx, ty;
  if (touchReport(tx, ty)) {
    touchRawX = tx;
    touchRawY = ty;
    at = millis() | 1;
  }
  // The chip reports less often than we ask: a finger stays down until the reports stop.
  if (!at || millis() - at > 40) return false;
  x = touchRawY;
  y = 239 - touchRawX;
  return true;
}

// ---------------------------------------------------------------- motion sensor

// QMI8658 on the other I2C bus (SDA 11, SCL 10). Only its accelerometer, to know which way is down.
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
  Wire.begin(11, 10, 400000);
  for (uint8_t address : {0x6B, 0x6A}) {
    imu = address;
    uint8_t id = 0;
    if (imuRead(0x00, &id, 1) && id == 0x05) {
      imuWrite(0x60, 0xB0);  // reset: it keeps its settings while the board has power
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

// ---------------------------------------------------------------- card, power

static bool boardMountCard() {
  pinMode(21, OUTPUT);
  digitalWrite(21, HIGH);  // the card's D3: high selects SD mode
  SD_MMC.setPins(14, 17, 16);
  bool ok = SD_MMC.begin("/sdcard", true, false);  // one data line; never formats a card that fails to mount
  if (!ok) SD_MMC.end();
  return ok;
}

// First thing at start: on battery the board only stays on while we hold it.
static void boardBegin() {
  gpio_hold_dis(GPIO_NUM_5);  // the backlight was held dark while off
  pinMode(POWER_HOLD, OUTPUT);
  digitalWrite(POWER_HOLD, HIGH);
  pinMode(POWER_KEY, INPUT_PULLUP);
}

static const char *boardScreen(Panel &) {
  return touchChip == CST328 ? "st7789 touch=cst328" : touchChip == CST3530 ? "st7789 touch=cst3530" : "st7789 touch=none";
}

// GPIO8 sits on the battery through 200k/100k. The factor is the correction of Waveshare's demo.
static int boardBatteryMv() {
  long sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(8);
  return (int)(sum / 16 * 3 / 0.990476f);
}

// A computer on the cable numbers its USB frames every millisecond; a charger does not.
static bool boardUsbHost() {
  uint32_t before = USB_SERIAL_JTAG.fram_num.sof_frame_index;
  delay(3);
  return USB_SERIAL_JTAG.fram_num.sof_frame_index != before;
}

// The power key: 1 for a short press (on release), 2 once it has been held two seconds.
static int boardPowerKey() {
  static bool armed = false;  // the key has been let go since start: the press that switched on does not count
  static uint32_t since = 0;
  static bool held = false;
  if (digitalRead(POWER_KEY) == LOW) {
    if (!armed) return 0;
    if (!since) since = millis() | 1;
    if (!held && millis() - since > 2000) {
      held = true;
      return 2;
    }
    return 0;
  }
  int press = since && !held && millis() - since > 30 ? 1 : 0;
  armed = true;
  held = false;
  since = 0;
  return press;
}

// Off. On battery, letting go of the hold cuts the power. On the cable the board stays powered, so the chip sleeps;
// the power key starts it again either way. The screen must already be dark.
static void boardPowerDown() {
  while (digitalRead(POWER_KEY) == LOW) delay(20);
  delay(100);
  pinMode(5, OUTPUT);
  digitalWrite(5, LOW);  // backlight
  gpio_hold_en(GPIO_NUM_5);
  gpio_deep_sleep_hold_en();
  digitalWrite(POWER_HOLD, LOW);
  delay(300);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)POWER_KEY, 0);
  esp_deep_sleep_start();
}
