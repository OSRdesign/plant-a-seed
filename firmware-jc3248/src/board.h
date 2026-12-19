// Pins and settings of the Guition JC3248W535EN. ESP32-S3-N16R8, 3.5" 320x480 IPS (AXS15231B on QSPI), capacitive
// touch in the same chip (I2C), SD card on SPI, I2S amplifier and speaker, battery on an ADC pin.
//
// The display controller only updates reliably with whole frames, and LovyanGFX has no driver for it. So the screen
// is a frame in PSRAM that LovyanGFX draws into, and present() sends it through Arduino_GFX.
#pragma once
#define LGFX_USE_V1
#include <SD.h>
#include <SPI.h>
#include <LovyanGFX.hpp>
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <soc/usb_serial_jtag_struct.h>

#define BOARD_ID "jc3248"
#define CARD SD

// Not constants: the board can be held four ways, and the screen is 320 wide on two of them.
static int W = 480, H = 320, VIEW_H = 272;
static const int TABS_H = 48;
static const int BOOT_BUTTON = 0;
static const int BACKLIGHT = 1;

class Panel : public lgfx::LGFX_Sprite {
  Arduino_DataBus *bus = nullptr;
  Arduino_AXS15231B *glass = nullptr;

 public:
  bool dirty = false;  // drawn into since the last present()

  void start(int rotation) {
    ledcSetup(0, 5000, 8);
    ledcAttachPin(BACKLIGHT, 0);
    ledcWrite(0, 0);  // dark until there is a picture
    bus = new Arduino_ESP32QSPI(45, 47, 21, 48, 40, 39);
    glass = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, 320, 480);
    glass->begin(40000000);
    setColorDepth(16);
    setPsram(true);
    createSprite(320, 480);
    setRotation(rotation);
    fillScreen(0);
    dirty = true;
    present();
  }

  // Send the frame, if it changed.
  void present() {
    if (!dirty || !getBuffer()) return;
    // The driver takes its transfer buffers from internal memory as it goes, and stops the chip if there is none.
    if (heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) < 8 * 1024) return;
    dirty = false;
    glass->draw16bitBeRGBBitmap(0, 0, (uint16_t *)getBuffer(), 320, 480);  // the frame keeps pixels big-endian
  }

  void setBrightness(int level) { ledcWrite(0, constrain(level, 0, 255)); }
  void sleep() { glass->displayOff(); }
};

// ---------------------------------------------------------------- touch

static const uint8_t TOUCH_ADDR = 0x3B;
static bool touchSeen = false;

static void touchBegin() {
  Wire.begin(4, 8, 400000);
  Wire.beginTransmission(TOUCH_ADDR);
  touchSeen = Wire.endTransmission() == 0;
}

// One report, in the chip's own portrait coordinates (320x480). 1: a finger, 0: none, -1: no answer or junk.
static int touchReport(int &tx, int &ty) {
  static const uint8_t ask[] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 8};
  uint8_t d[8];
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(ask, sizeof(ask));
  if (Wire.endTransmission() || Wire.requestFrom((int)TOUCH_ADDR, 8) != 8) return -1;
  for (uint8_t &b : d) b = Wire.read();
  if (d[0] != 0 || d[1] > 5) return -1;  // the chip sometimes answers a read with junk: a real reply starts with 0
  if (!d[1]) return 0;
  tx = (d[2] & 0x0F) << 8 | d[3];
  ty = (d[4] & 0x0F) << 8 | d[5];
  return tx < 320 && ty < 480 ? 1 : -1;
}

// Where the finger is, on the landscape screen the right way up (rotation 1).
static bool boardTouch(Panel &, int &x, int &y) {
  static uint32_t at = 0;
  static int lx = 0, ly = 0;
  int tx, ty, got = touchReport(tx, ty);
  if (got == 1) {
    lx = ty;
    ly = 319 - tx;
    at = millis() | 1;
  } else if (got == 0) {
    at = 0;
  }
  if (!at || millis() - at > 60) return false;  // junk keeps the finger where it was for a moment
  x = lx;
  y = ly;
  return true;
}

// A frame takes tens of milliseconds to draw and send, longer than a quick tap. So the chip is read by its own task
// every 10 ms, and the loop works through what it saw meanwhile.
struct TouchSample {
  bool down;
  int16_t x, y;
};
static QueueHandle_t touchQueue = NULL;

static void touchTask(void *panel) {
  for (;;) {
    int x = 0, y = 0;
    const bool down = boardTouch(*(Panel *)panel, x, y);
    const TouchSample sample = {down, (int16_t)x, (int16_t)y};
    xQueueSend(touchQueue, &sample, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static void touchStart(Panel &panel) {
  touchQueue = xQueueCreate(48, sizeof(TouchSample));
  xTaskCreate(touchTask, "touch", 3072, &panel, 3, NULL);
}

// ---------------------------------------------------------------- card, power

static bool boardMountCard() {
  static SPIClass spi(HSPI);
  spi.begin(12, 13, 11, 10);  // SCK, MISO, MOSI, CS
  bool ok = SD.begin(10, spi, 20000000);
  if (!ok) SD.end();
  return ok;
}

static void boardBegin() { gpio_hold_dis((gpio_num_t)BACKLIGHT); }  // the backlight was held dark while off

static const char *boardScreen(Panel &) { return touchSeen ? "axs15231b touch=ok" : "axs15231b touch=none"; }

// GPIO5 sits on the battery through a divider. The factor was measured with a multimeter (4.08 V read 2.44 V).
static int boardBatteryMv() {
  long sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(5);
  return (int)(sum / 16 * 167 / 100);
}

// A computer on the cable numbers its USB frames every millisecond; a charger does not.
static bool boardUsbHost() {
  uint32_t before = USB_SERIAL_JTAG.fram_num.sof_frame_index;
  delay(3);
  return USB_SERIAL_JTAG.fram_num.sof_frame_index != before;
}

// Off: there is no switch for the battery, so the chip sleeps until BOOT is pressed. The screen must already be dark.
static void boardPowerDown() {
  while (digitalRead(BOOT_BUTTON) == LOW) delay(20);
  delay(100);
  ledcDetachPin(BACKLIGHT);
  pinMode(BACKLIGHT, OUTPUT);
  digitalWrite(BACKLIGHT, LOW);
  gpio_hold_en((gpio_num_t)BACKLIGHT);
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BUTTON, 0);
  esp_deep_sleep_start();
}
