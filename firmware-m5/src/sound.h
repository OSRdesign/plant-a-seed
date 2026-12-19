// Short tunes on the buzzer (GPIO2), played from the main loop without waiting.
#pragma once

enum { SND_ASK, SND_DONE, SND_OOPS };
static const int BUZZER = 2, BUZZER_CHANNEL = 2;
static uint8_t volume = 1;  // 0 off, 1 on: a buzzer has one loudness

struct Note {
  uint16_t hz, ms;  // hz 0 is a rest; ms 0 ends the tune
};
static const Note TUNES[][5] = {
    {{1760, 120}, {0, 60}, {2349, 180}, {0, 0}},
    {{1319, 90}, {1760, 90}, {2637, 160}, {0, 0}},
    {{880, 180}, {0, 60}, {587, 260}, {0, 0}},
};
static const Note *tune = nullptr;
static uint32_t noteUntil = 0;

static void soundBegin() {
  ledcSetup(BUZZER_CHANNEL, 2000, 10);
  ledcAttachPin(BUZZER, BUZZER_CHANNEL);
  ledcWrite(BUZZER_CHANNEL, 0);
}

static void playSound(int which) {
  static uint32_t last[3];
  if (!volume || (last[which] && millis() - last[which] < 2000)) return;  // the same news twice is one sound
  last[which] = millis();
  tune = TUNES[which];
  noteUntil = 0;
}

static void soundTick() {
  if (!tune || (noteUntil && (int32_t)(millis() - noteUntil) < 0)) return;
  if (!tune->ms) {
    ledcWrite(BUZZER_CHANNEL, 0);
    tune = nullptr;
    return;
  }
  if (tune->hz) ledcWriteTone(BUZZER_CHANNEL, tune->hz);
  else ledcWrite(BUZZER_CHANNEL, 0);
  noteUntil = millis() + tune->ms;
  tune++;
}
