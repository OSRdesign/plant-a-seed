// The RGB LED on the back of the board. Included by main.cpp after prefs.
// Short events play once; lasting conditions repeat for as long as they hold.
#pragma once

struct Glow {
  uint8_t r, g, b;
};
static const Glow DARK = {0, 0, 0}, RED_G = {255, 0, 0}, GREEN_G = {0, 255, 40}, BLUE_G = {0, 60, 255},
                  AMBER_G = {255, 120, 0}, WHITE_G = {200, 200, 200}, CLAY_G = {255, 60, 10}, PINK_G = {255, 20, 110},
                  TEAL_G = {0, 200, 180};

enum LedEvent { EV_NONE, EV_BOOT, EV_USB, EV_BLE, EV_LOST, EV_DONE, EV_ERROR, EV_ALLOW, EV_DENY, EV_TOPC,
                EV_HIGH, EV_VERY_HIGH, EV_RESET, EV_LONG, EV_CONTEXT };

// What is going on right now.
struct LedNow {
  bool pairing, asking, needsYou, working, lowPc, planted, watered;
  uint32_t askLeft, holding;  // ms
  bool nagging;               // Claude has been waiting for you for a while
};

static bool ledOn = true;
static int ledPower = 45;  // percent of full power: at 100 it dazzles
static int ledGreen = 100;  // percent: the green of the two-USB board's LED is much stronger
static int ledBoost = 100;  // percent: and the rest of that LED is weaker
static LedEvent ledEvent = EV_NONE;
static uint32_t ledEventAt = 0, ledDemoAt = 0;  // demo: non-zero while it plays

static void ledFire(LedEvent e) {
  ledEvent = e;
  ledEventAt = millis();
}

static Glow dim(Glow c, float k) {
  k = constrain(k, 0.0f, 1.0f);
  return {(uint8_t)(c.r * k), (uint8_t)(c.g * k), (uint8_t)(c.b * k)};
}
static float breathe(uint32_t t, uint32_t period) { return (1 - cosf((t % period) * TWO_PI / period)) / 2; }
// `count` flashes of `on` ms separated by `off` ms.
static bool flashes(uint32_t t, int count, int on, int off) { return t < (uint32_t)count * (on + off) && t % (on + off) < (uint32_t)on; }

// The one-off patterns. Returns false when finished.
static bool eventGlow(LedEvent e, uint32_t t, Glow &c) {
  uint32_t length = 0;
  c = DARK;
  switch (e) {
    case EV_BOOT: length = 900; c = t < 300 ? RED_G : t < 600 ? GREEN_G : BLUE_G; break;
    case EV_USB: length = 600; if (flashes(t, 2, 150, 150)) c = WHITE_G; break;
    case EV_BLE: length = 900; if (flashes(t, 3, 150, 150)) c = BLUE_G; break;
    case EV_LOST: length = 1600; c = dim(AMBER_G, 1 - t / 1600.0f); break;
    case EV_DONE: length = 2400; c = dim(GREEN_G, breathe(t, 800)); break;
    case EV_ERROR: length = 900; if (flashes(t, 3, 180, 120)) c = RED_G; break;
    case EV_ALLOW: length = 700; c = GREEN_G; break;
    case EV_DENY: length = 700; c = RED_G; break;
    case EV_TOPC: length = 500; c = BLUE_G; break;
    case EV_HIGH: length = 1800; c = dim(AMBER_G, breathe(t, 900)); break;
    case EV_VERY_HIGH: length = 2000; if (flashes(t, 4, 250, 250)) c = RED_G; break;
    case EV_RESET: length = 2400; c = dim(TEAL_G, breathe(t, 1200)); break;
    case EV_LONG: {  // a long task is finished: a rainbow, three times round
      length = 6000;
      const Glow wheel[] = {RED_G, AMBER_G, GREEN_G, TEAL_G, BLUE_G, PINK_G};
      Glow from = wheel[(t / 330) % 6], to = wheel[(t / 330 + 1) % 6];
      float k = (t % 330) / 330.0f;
      c = {(uint8_t)(from.r + (to.r - from.r) * k), (uint8_t)(from.g + (to.g - from.g) * k), (uint8_t)(from.b + (to.b - from.b) * k)};
      break;
    }
    case EV_CONTEXT:  // long, short, short, twice
      length = 3200;
      if (t % 1600 < 600 || (t % 1600 >= 750 && t % 1600 < 900) || (t % 1600 >= 1050 && t % 1600 < 1200)) c = AMBER_G;
      break;
    default: break;
  }
  return t < length;
}

static Glow ledColour(const LedNow &n, uint32_t now) {
  Glow c;
  if (n.pairing) return now % 400 < 200 ? BLUE_G : DARK;
  if (n.asking) {
    if (n.holding) return dim(GREEN_G, 0.15f + n.holding / 1200.0f);  // brightens while you hold to allow
    uint32_t period = n.askLeft < 5000 ? 260 : 700;                   // hurries near the end
    return now % period < period / 2 ? AMBER_G : DARK;
  }
  if (ledEvent != EV_NONE) {
    if (eventGlow(ledEvent, now - ledEventAt, c)) return c;
    ledEvent = EV_NONE;
  }
  if (n.nagging) {  // red and amber, in bursts
    uint32_t t = now % 4000;
    return flashes(t, 6, 130, 90) ? ((t / 220) % 2 ? AMBER_G : RED_G) : DARK;
  }
  if (n.planted) return (now / 200) % 2 ? PINK_G : GREEN_G;
  if (n.watered) return dim(TEAL_G, breathe(now, 2000));
  if (n.needsYou) return flashes(now % 2000, 2, 150, 150) ? AMBER_G : DARK;  // double blink
  if (n.lowPc && now % 20000 < 600) return flashes(now % 20000, 2, 150, 150) ? RED_G : DARK;
  if (n.working) return dim(CLAY_G, 0.04f + 0.3f * breathe(now, 3200));  // a quiet breathing
  return DARK;
}

// The demonstration: every pattern with its name.
static const uint32_t DEMO_STEP = 3500;
struct Demo {
  const char *name;
  LedEvent event;
  LedNow now;
};
static const Demo DEMOS[] = {
    {"Starting up", EV_BOOT, {}},
    {"Connected by cable", EV_USB, {}},
    {"Connected by Bluetooth", EV_BLE, {}},
    {"Connection lost", EV_LOST, {}},
    {"Claude is working", EV_NONE, {false, false, false, true}},
    {"Permission question", EV_NONE, {false, true, false, false, false, false, false, 20000, 0}},
    {"Question running out", EV_NONE, {false, true, false, false, false, false, false, 3000, 0}},
    {"Allowed", EV_ALLOW, {}},
    {"Denied", EV_DENY, {}},
    {"Sent to the computer", EV_TOPC, {}},
    {"Claude needs you", EV_NONE, {false, false, true}},
    {"Waiting over 2 minutes", EV_NONE, {false, false, false, false, false, false, false, 0, 0, true}},
    {"Done", EV_DONE, {}},
    {"Long task finished", EV_LONG, {}},
    {"Something failed", EV_ERROR, {}},
    {"Context nearly full", EV_CONTEXT, {}},
    {"Usage passed 75%", EV_HIGH, {}},
    {"Usage passed 90%", EV_VERY_HIGH, {}},
    {"Usage window reset", EV_RESET, {}},
    {"Computer low on space", EV_NONE, {false, false, false, false, true}},
    {"Pairing code shown", EV_NONE, {true}},
    {"Seed planted", EV_NONE, {false, false, false, false, false, true}},
    {"Tree watered today", EV_NONE, {false, false, false, false, false, false, true}},
};
static const int DEMO_COUNT = sizeof(DEMOS) / sizeof(DEMOS[0]);

static const char *ledDemoName() {
  if (!ledDemoAt) return nullptr;
  uint32_t i = (millis() - ledDemoAt) / DEMO_STEP;
  return i < DEMO_COUNT ? DEMOS[i].name : nullptr;
}

#if HAS_LED
static void ledWrite(Glow c) {  // active low
  const uint8_t v[] = {c.r, (uint8_t)(c.g * ledGreen / 100), c.b};
  for (int i = 0; i < 3; i++) ledcWrite(i, 255 - min(255, v[i] * ledPower * ledBoost / 10000));
}

#else
static void ledWrite(Glow) {}
#endif

static void ledUpdate(const LedNow &real) {
  uint32_t now = millis();
  if (ledDemoAt && !real.asking && !real.pairing) {  // a real question always wins
    uint32_t t = now - ledDemoAt, i = t / DEMO_STEP;
    if (i < DEMO_COUNT) {
      Glow c = DARK;  // long patterns are cut at the end of their step
      if (DEMOS[i].event != EV_NONE) eventGlow(DEMOS[i].event, t % DEMO_STEP, c);
      else {
        LedEvent keep = ledEvent;
        ledEvent = EV_NONE;
        c = ledColour(DEMOS[i].now, DEMOS[i].now.lowPc ? t % DEMO_STEP : now);
        ledEvent = keep;
      }
      ledWrite(c);
      return;
    }
    ledDemoAt = 0;
  }
  ledWrite(ledOn ? ledColour(real, now) : DARK);
}

static void ledBegin() {
#if HAS_LED
  for (int i = 0; i < 3; i++) {
    ledcSetup(i, 5000, 8);
    ledcWrite(i, 255);
    ledcAttachPin(LED_PINS[i], i);
  }
#endif
  ledOn = prefs.getBool("led", true);
  if (ledOn) ledFire(EV_BOOT);
}
