// Short signals on the speaker (I2S amplifier: BCLK 42, LRCK 2, DIN 41). Played by their own task, so that the
// screen never waits for them.
#pragma once
#include <driver/i2s.h>

enum Sound : uint8_t { SND_ASK, SND_DONE, SND_OOPS, SND_COUNT };

static const int SOUND_RATE = 16000;
static const int SOUND_LEVEL[] = {0, 9000, 30000};  // off, low, high
static uint8_t volume = 1;
static QueueHandle_t soundQueue = NULL;

static void soundTask(void *) {
  static const int NOTES[SND_COUNT][3] = {{880, 1175, 880}, {660, 880, 1320}, {440, 330, 0}};  // Hz, 0 ends
  static int16_t buf[256 * 2];
  for (;;) {
    uint8_t which;
    if (!xQueueReceive(soundQueue, &which, portMAX_DELAY)) continue;
    const int level = SOUND_LEVEL[volume];
    for (int n = 0; n < 3 && NOTES[which][n] && level; n++) {
      const bool isLast = n == 2 || !NOTES[which][n + 1];
      const int total = SOUND_RATE * (isLast ? 220 : 130) / 1000;
      float phase = 0;
      for (int done = 0; done < total;) {
        const int count = min(256, total - done);
        for (int i = 0; i < count; i++, done++) {
          phase += TWO_PI * NOTES[which][n] / SOUND_RATE;
          // Each note fades in and out: a square edge would click.
          const float shape = min(1.0f, min(done, total - done) / 160.0f);
          buf[2 * i] = buf[2 * i + 1] = (int16_t)(sinf(phase) * level * shape);
        }
        size_t wrote;
        i2s_write(I2S_NUM_0, buf, count * 4, &wrote, portMAX_DELAY);
      }
    }
  }
}

static void soundBegin() {
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = SOUND_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = 256;
  cfg.tx_desc_auto_clear = true;  // silence, not the last note again
  i2s_pin_config_t pins = {I2S_PIN_NO_CHANGE, 42, 2, 41, I2S_PIN_NO_CHANGE};
  if (i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL) != ESP_OK || i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK) return;
  soundQueue = xQueueCreate(2, 1);
  xTaskCreate(soundTask, "sound", 3072, NULL, 2, NULL);
}

// The same signal is not repeated within two seconds: a question arrives both as a state and as a card.
static void play(Sound which) {
  static uint32_t last[SND_COUNT] = {0};
  if (!soundQueue || !volume || (last[which] && millis() - last[which] < 2000)) return;
  last[which] = millis() | 1;
  const uint8_t w = which;
  xQueueSend(soundQueue, &w, 0);
}
