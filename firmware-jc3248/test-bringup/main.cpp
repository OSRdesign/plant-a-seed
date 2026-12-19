// Bring-up test of the JC3248W535EN: colours and corners, touch, speaker, battery. Reports on the serial port.
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <driver/i2s.h>

static Arduino_DataBus *bus = new Arduino_ESP32QSPI(45, 47, 21, 48, 40, 39);
static Arduino_GFX *panel = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, 320, 480);
static Arduino_Canvas *gfx = new Arduino_Canvas(320, 480, panel);

static int tx = -1, ty = -1, touches = 0;

static bool touchRead(int &x, int &y) {
  const uint8_t ask[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 8, 0, 0, 0};
  uint8_t d[8];
  Wire.beginTransmission(0x3B);
  Wire.write(ask, sizeof(ask));
  if (Wire.endTransmission()) return false;
  if (Wire.requestFrom(0x3B, 8) != 8) return false;
  for (uint8_t &b : d) b = Wire.read();
  if (d[0] != 0 || d[1] != 1) return false;  // the chip sometimes answers with junk
  x = (d[2] & 0x0F) << 8 | d[3];
  y = (d[4] & 0x0F) << 8 | d[5];
  return x < 320 && y < 480;
}

static void tone(int hz, int ms) {
  static int16_t buf[256 * 2];
  static float phase = 0;
  for (int left = 16000 * ms / 1000; left > 0; left -= 256) {
    for (int i = 0; i < 256; i++) {
      phase += TWO_PI * hz / 16000;
      buf[2 * i] = buf[2 * i + 1] = hz ? (int16_t)(sinf(phase) * 5000) : 0;
    }
    size_t n;
    i2s_write(I2S_NUM_0, buf, sizeof(buf), &n, portMAX_DELAY);
  }
}

static void chime() {
  tone(660, 150);
  tone(880, 150);
  tone(1320, 250);
  tone(0, 120);
}

static int batteryMv() { return analogReadMilliVolts(5) * 167 / 100; }

static void draw() {
  gfx->fillScreen(BLACK);
  const uint16_t c[] = {RED, GREEN, BLUE, WHITE};
  const char *n[] = {"RED", "GREEN", "BLUE", "WHITE"};
  for (int i = 0; i < 4; i++) {
    gfx->fillRect(20, 60 + i * 60, 90, 45, c[i]);
    gfx->setTextColor(WHITE);
    gfx->setTextSize(3);
    gfx->setCursor(125, 72 + i * 60);
    gfx->print(n[i]);
  }
  gfx->setTextSize(2);
  gfx->setCursor(8, 8);
  gfx->print("TOP LEFT");
  gfx->setCursor(188, 8);
  gfx->print("TOP RIGHT");
  gfx->setCursor(8, 456);
  gfx->print("BOTTOM LEFT");
  gfx->setCursor(60, 320);
  gfx->printf("battery %d mV", batteryMv());
  gfx->setCursor(60, 350);
  gfx->print("touch: sound");
  gfx->setCursor(60, 380);
  gfx->printf("%d  (%d,%d)", touches, tx, ty);
  if (tx >= 0) gfx->fillCircle(tx, ty, 8, YELLOW);
  gfx->flush();
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("begin=%d psram=%u\n", gfx->begin(40000000), ESP.getPsramSize());
  pinMode(1, OUTPUT);
  digitalWrite(1, HIGH);
  Wire.begin(4, 8, 400000);
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = 16000;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 6;
  cfg.dma_buf_len = 256;
  cfg.tx_desc_auto_clear = true;
  i2s_pin_config_t pins = {I2S_PIN_NO_CHANGE, 42, 2, 41, I2S_PIN_NO_CHANGE};
  Serial.printf("i2s=%d %d\n", i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL), i2s_set_pin(I2S_NUM_0, &pins));
  draw();
  chime();
}

void loop() {
  static bool down = false;
  static uint32_t said = 0;
  int x, y;
  bool now = touchRead(x, y);
  if (now) tx = x, ty = y;
  if (now && !down) {
    touches++;
    Serial.printf("touch %d %d\n", x, y);
    draw();
    chime();
  }
  down = now;
  if (millis() - said > 3000) {
    said = millis();
    Serial.printf("bat %d mV touches %d\n", batteryMv(), touches);
    draw();
  }
  delay(20);
}
