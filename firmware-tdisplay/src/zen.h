// (Scaled for the dongle's 160x80 screen from firmware-cyd/src/zen.h.)
// The zen garden screensaver, seen from above: the mascot carries in one to nine round rocks, rakes shapes
// around them and fills the rest of the sand with lines, salutes, and begins another.
//
// It is not an animation that loops: it moves slowly, only while it is on screen, and carries on where it
// stopped, even after the board has been unplugged. Only the plan is saved; the sand is raked again from it.
// The raked sand is kept in a small 4-colour picture (3 KB, only while this screensaver is in use).
#pragma once

static int ZEN_W = 160, ZEN_H = 80;  // the garden's size in its own units; the picture is ZZ times larger
static float ZZ = 1;                  // picture pixels per unit: 2 on the T-Display, which draws it at full size
static int Z(float v) { return lroundf(v * ZZ); }
static const int MAX_ROCKS = 9, MAX_STROKES = 40;
static const float SALUTE_FOR = 20;   // seconds, before the next garden
static const uint8_t ZEN_FORMAT = 3;  // of what is saved

enum ZenPhase { ZEN_CARRY, ZEN_SET, ZEN_LEAVE, ZEN_GO, ZEN_RAKE, ZEN_HOME, ZEN_DONE };

struct ZenRock {
  float x, y, r, keep;  // keep: the straight lines stay this far away
  uint8_t shade;
};

struct ZenStroke {
  int8_t rock;  // a ring around this rock, or -1 for a line across
  float at;     // ring: distance of the middle tine from the rock's centre; line: its row or column
};

struct ZenSaved {  // everything needed to carry on
  uint8_t format;
  ZenRock rocks[MAX_ROCKS];
  int rockCount, placed, stroke, sides, rings;
  bool upright;        // the lines run up and down
  float wave, turn;    // how wavy the lines are; how the shapes are turned
  float x, y, u;
  ZenPhase phase;
};

static struct Zen : ZenSaved {
  LGFX_Sprite *sand = nullptr;
  ZenStroke strokes[MAX_STROKES];
  int strokeCount = 0;
  float timer = 0;
  uint32_t last = 0;
  bool planned = false;
} zen;

static float noise(int i, int seed) {  // the same "random" number every time, 0..1
  uint32_t h = i * 374761393u + seed * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
}

static float zenRandom(float low, float high) { return low + (esp_random() % 10001) / 10000.0f * (high - low); }

static void zenSave() {
  if (!zen.planned) return;
  zen.format = ZEN_FORMAT;
  prefs.putBytes("zen", static_cast<ZenSaved *>(&zen), sizeof(ZenSaved));
}

// Where one tine is, `u` (0..1) along a stroke. `o` is its place across the rake.
static void zenPoint(const ZenStroke &s, float u, float o, float &x, float &y) {
  if (s.rock >= 0) {
    const ZenRock &k = zen.rocks[s.rock];
    float a = zen.turn + u * TWO_PI, r = s.at + o;
    if (zen.sides) {  // a polygon: further out towards the corners
      float part = TWO_PI / zen.sides;
      r /= cosf(fmodf(u * TWO_PI, part) - part / 2);
    }
    x = k.x + cosf(a) * r;
    y = k.y + sinf(a) * r;
    return;
  }
  float length = zen.upright ? ZEN_H : ZEN_W;
  int number = (int)(s.at / 6);
  float along = (number % 2 ? 1 - u : u) * (length + 8) - 4;  // back and forth, like a field being ploughed
  float across = s.at + o + zen.wave * sinf(along / 9);
  x = zen.upright ? across : along;
  y = zen.upright ? along : across;
}

static float zenLength(const ZenStroke &s) {
  if (s.rock < 0) return (zen.upright ? ZEN_H : ZEN_W) + 8;
  return TWO_PI * s.at * (zen.sides == 4 ? 1.27f : 1.05f);
}

static bool zenBlocked(const ZenStroke &s, float x, float y) {
  if (s.rock >= 0) {  // where rocks stand close, their rings stop halfway
    const ZenRock &own = zen.rocks[s.rock];
    float mine = hypotf(x - own.x, y - own.y) - own.r;
    for (int i = 0; i < zen.rockCount; i++)
      if (i != s.rock && hypotf(x - zen.rocks[i].x, y - zen.rocks[i].y) - zen.rocks[i].r < mine) return true;
    return false;
  }
  for (int i = 0; i < zen.rockCount; i++) {
    float dx = x - zen.rocks[i].x, dy = y - zen.rocks[i].y;
    if (dx * dx + dy * dy < zen.rocks[i].keep * zen.rocks[i].keep) return true;
  }
  return false;
}

// A line ZZ pixels thick in the garden's units (palette pictures cannot blend, so no wide line).
static void zenLine(LGFX_Sprite &s, float x0, float y0, float x1, float y1, uint32_t c) {
  for (int k = 0; k < Z(1); k++) s.drawLine(Z(x0), Z(y0) + k, Z(x1), Z(y1) + k, c);
}

// Rake from `from` to `to` along a stroke: four grooves, each a shadow with a lit edge below.
static void zenGroove(const ZenStroke &s, float from, float to) {
  int steps = max(1, (int)((to - from) * zenLength(s) / 2) + 1);
  for (float o : {-2.5f, 0.0f, 2.5f}) {
    float px, py;
    zenPoint(s, from, o, px, py);
    for (int i = 1; i <= steps; i++) {
      float x, y;
      zenPoint(s, from + (to - from) * i / steps, o, x, y);
      if (!zenBlocked(s, x, y)) {
        zenLine(*zen.sand, px, py + 1, x, y + 1, 2);
        zenLine(*zen.sand, px, py, x, y, 1);
      }
      px = x;
      py = y;
    }
  }
}

static void zenSmooth() {
  if (!zen.sand) return;
  zen.sand->fillScreen(0);
  for (int i = 0; i < 380; i++) zen.sand->fillRect(Z(noise(i, 31) * ZEN_W), Z(noise(i, 32) * ZEN_H), Z(1), Z(1), 3);  // grains, always the same
}

static void zenEnter() {  // the mascot comes in from the side nearest to where the next rock goes
  const ZenRock &k = zen.rocks[zen.placed];
  zen.x = k.x < ZEN_W / 2 ? -15 : ZEN_W + 15;
  zen.y = k.y;
  zen.phase = ZEN_CARRY;
}

// Which shape surrounds the rocks, and which way the lines run.
static void zenStyle() {
  const int shapes[] = {0, 0, 4, 6, 8};
  zen.sides = shapes[esp_random() % 5];
  zen.turn = zen.sides == 4 ? (esp_random() % 2 ? 0 : PI / 4) : zenRandom(0, TWO_PI);
  zen.upright = esp_random() % 3 == 0;
  zen.wave = esp_random() % 2 ? zenRandom(1.0f, 2.0f) : 0;
  zen.rockCount = zen.strokeCount = zen.placed = zen.stroke = 0;
  zen.u = 0;
  zen.planned = true;
}

// A rock somewhere: the fewer there are, the bigger they and their shapes can be.
static ZenRock zenRock(int among) {
  ZenRock k;
  k.r = among == 1 ? zenRandom(6, 9) : among < 6 ? zenRandom(4, 6) : zenRandom(3, 5);
  float stretch = zen.sides ? 1 / cosf(PI / zen.sides) : 1;  // corners reach further than sides
  k.keep = (k.r + 4 + (zen.rings - 1) * 6 + 3) * stretch;
  k.x = zenRandom(k.r + 7, ZEN_W - k.r - 7);
  k.y = zenRandom(k.r + 8, ZEN_H - k.r - 7);
  k.shade = esp_random() % 3;
  return k;
}

// What to rake, once the rocks are known: rings around each, then lines everywhere else.
static void zenStrokes() {
  zen.strokeCount = 0;
  for (int i = 0; i < zen.rockCount; i++)
    for (int ring = 0; ring < zen.rings; ring++) zen.strokes[zen.strokeCount++] = {(int8_t)i, zen.rocks[i].r + 4 + ring * 6};
  for (float at = 3.5f; at < (zen.upright ? ZEN_W : ZEN_H) && zen.strokeCount < MAX_STROKES; at += 6)
    zen.strokes[zen.strokeCount++] = {-1, at};
}

// A new garden. `count` rocks, kept well apart if there is room, closer if not (their rings then meet halfway).
static void zenPlan(int count = 0) {
  zenSmooth();
  zenStyle();
  if (count < 1 || count > MAX_ROCKS) count = 1 + esp_random() % MAX_ROCKS;
  zen.rings = count == 1 ? 3 : count < 5 && zen.sides != 4 ? 2 : 1;
  for (int attempt = 0; attempt < 3000 && zen.rockCount < count; attempt++) {
    ZenRock k = zenRock(count);
    if (count == 1) k.x = zenRandom(50, ZEN_W - 50), k.y = zenRandom(28, ZEN_H - 28);
    bool free = true, roomy = attempt < 600;
    for (int i = 0; i < zen.rockCount; i++) {
      float apart = roomy ? k.keep + zen.rocks[i].keep : k.r + zen.rocks[i].r + 9;
      free &= hypotf(k.x - zen.rocks[i].x, k.y - zen.rocks[i].y) > apart;
    }
    if (free) zen.rocks[zen.rockCount++] = k;
  }
  zenStrokes();
  zenEnter();
  zenSave();
}

// Walk towards a point; true once there.
static bool zenWalk(float x, float y, float step) {
  float dx = x - zen.x, dy = y - zen.y, far = hypotf(dx, dy);
  if (far <= step) {
    zen.x = x;
    zen.y = y;
    return true;
  }
  zen.x += dx / far * step;
  zen.y += dy / far * step;
  return false;
}

static void zenStep(float dt) {
  switch (zen.phase) {
    case ZEN_CARRY:
      if (zenWalk(zen.rocks[zen.placed].x, zen.rocks[zen.placed].y, 21 * dt)) {
        zen.phase = ZEN_SET;
        zen.timer = 1.2f;
      }
      break;
    case ZEN_SET:
      if ((zen.timer -= dt) <= 0) {
        zen.placed++;
        zen.phase = ZEN_LEAVE;
      }
      break;
    case ZEN_LEAVE:
      if (zenWalk(zen.x < ZEN_W / 2 ? -15 : ZEN_W + 15, zen.y, 27 * dt)) {
        if (zen.placed < zen.rockCount) zenEnter();
        else zen.phase = ZEN_GO;
      }
      break;
    case ZEN_GO: {
      float x, y;
      zenPoint(zen.strokes[zen.stroke], 0, 0, x, y);
      if (zenWalk(x, y, 30 * dt)) {
        zen.phase = ZEN_RAKE;
        zen.u = 0;
      }
      break;
    }
    case ZEN_RAKE: {
      const ZenStroke &s = zen.strokes[zen.stroke];
      float next = min(1.0f, zen.u + (s.rock >= 0 ? 11 : 18) * dt / zenLength(s));
      zenGroove(s, zen.u, next);
      zen.u = next;
      zenPoint(s, next, 0, zen.x, zen.y);
      if (next >= 1) zen.phase = ++zen.stroke < zen.strokeCount ? ZEN_GO : ZEN_HOME;
      break;
    }
    case ZEN_HOME:
      if (zenWalk(ZEN_W - 17, ZEN_H - 18, 21 * dt)) {
        zen.phase = ZEN_DONE;
        zen.timer = 0;
      }
      break;
    case ZEN_DONE:
      if ((zen.timer += dt) >= SALUTE_FOR) zenPlan();
      break;
  }
}

static void zenFree() {
  if (!zen.sand) return;
  zenSave();
  zen.sand->deleteSprite();
  delete zen.sand;
  zen.sand = nullptr;
}

// Take up the saved garden, if there is a sound one.
static void zenLoad() {
  ZenSaved was;
  if (prefs.getBytesLength("zen") != sizeof(was) || prefs.getBytes("zen", &was, sizeof(was)) != sizeof(was)) return;
  if (was.format != ZEN_FORMAT || was.phase > ZEN_DONE || was.rockCount < 0 || was.rockCount > MAX_ROCKS ||
      was.placed < 0 || was.placed > was.rockCount || was.stroke < 0 || was.stroke > MAX_STROKES)
    return;
  static_cast<ZenSaved &>(zen) = was;
  zen.planned = true;
  zenStrokes();
  zen.timer = zen.phase == ZEN_SET ? 1.2f : 0;
}

// The sand as it should look now.
static void zenRakeAgain() {
  zenSmooth();
  for (int i = 0; i < zen.stroke && i < zen.strokeCount; i++) zenGroove(zen.strokes[i], 0, 1);
  if (zen.phase == ZEN_RAKE && zen.stroke < zen.strokeCount) zenGroove(zen.strokes[zen.stroke], 0, zen.u);
}

static bool zenReady() {
  if (zen.sand) return true;
  zen.sand = new LGFX_Sprite(&lcd);
  zen.sand->setColorDepth(2);
  if (!zen.sand->createSprite(Z(ZEN_W), Z(ZEN_H)) || !zen.sand->createPalette()) {
    zen.sand->deleteSprite();
    delete zen.sand;
    zen.sand = nullptr;
    return false;
  }
  zen.sand->setPaletteColor(0, 222, 200, 160);  // sand
  zen.sand->setPaletteColor(1, 172, 144, 106);  // bottom of a groove
  zen.sand->setPaletteColor(2, 248, 234, 202);  // its lit edge
  zen.sand->setPaletteColor(3, 206, 183, 142);  // a grain
  if (!zen.planned) zenLoad();
  if (zen.planned) zenRakeAgain();
  else zenPlan();
  zen.last = millis();
  return true;
}

// Move on by the time that passed; time spent off screen does not count.
static void zenTick() {
  uint32_t now = millis();
  float dt = min<uint32_t>(now - zen.last, 120) / 1000.0f;
  zen.last = now;
  ZenPhase before = zen.phase;
  zenStep(dt);
  if (zen.phase != before) zenSave();
}

static void zenRockAt(LGFX_Sprite &s, float x, float y, float r, int shade) {
  const uint8_t grey[3][3] = {{112, 114, 118}, {134, 128, 122}, {88, 94, 104}};
  const uint8_t *g = grey[shade % 3];
  s.fillEllipse(Z(x + 1), Z(y + r * 0.45f), Z(r + 1), Z(r * 0.75f), s.color565(168, 142, 106));  // shadow
  s.fillCircle(Z(x), Z(y), Z(r), s.color565(g[0], g[1], g[2]));
  s.fillCircle(Z(x - r * 0.25f), Z(y - r * 0.28f), Z(r * 0.58f), s.color565(g[0] + 22, g[1] + 22, g[2] + 22));
  s.fillRect(Z(x - r * 0.4f), Z(y - r * 0.45f), Z(1), Z(1), s.color565(g[0] + 56, g[1] + 56, g[2] + 56));
}

enum ZenArms { ARMS_DOWN, ARMS_UP, ARMS_SALUTE };

// The mascot, small, standing with its feet just below (x, y).
static void zenMascot(LGFX_Sprite &s, int x, int y, bool happy, int legs, ZenArms arms) {
  uint16_t body = s.color565(217, 119, 87), shade = s.color565(168, 84, 60), eye = s.color565(30, 20, 16);
  auto box = [&](int bx, int by, int w, int h, uint16_t c) { s.fillRect(Z(bx), Z(by), Z(w), Z(h), c); };
  box(x - 6, y - 8, 12, 8, body);
  box(x - 6, y, 12, 1, shade);
  box(x - 8, y - (arms == ARMS_UP ? 9 : 4), 2, 2, body);
  if (arms == ARMS_SALUTE) box(x + 6, y - (millis() / 250 % 2 ? 11 : 9), 2, 3, body);
  else box(x + 6, y - (arms == ARMS_UP ? 9 : 4), 2, 2, body);
  const int lx[] = {-5, -2, 1, 4};
  for (int i = 0; i < 4; i++) box(x + lx[i], y + 1, 1, 2 - (legs && (i + legs) % 2 ? 1 : 0), shade);
  for (int ex : {x - 4, x + 2}) {
    if (happy) box(ex, y - 5, 2, 1, eye);
    else box(ex, y - 6, 1, millis() % 5000 < 160 ? 1 : 3, eye);
  }
}

// The whole garden, onto the picture (160x80 units, ZZ pixels each).
static void drawZen(LGFX_Sprite &s) {
  zen.sand->pushSprite(&s, 0, 0);
  for (int i = 0; i < zen.rockCount; i++) {
    const ZenRock &k = zen.rocks[i];
    if (i < zen.placed) zenRockAt(s, k.x, k.y, k.r, k.shade);
    else s.drawCircle(Z(k.x), Z(k.y), Z(k.r), s.color565(140, 112, 80));  // on its way
  }
  int x = lroundf(zen.x), y = lroundf(zen.y);
  int legs = zen.phase == ZEN_SET || zen.phase == ZEN_DONE ? 0 : 1 + millis() / 280 % 2;
  if (zen.phase == ZEN_RAKE) {
    const ZenStroke &k = zen.strokes[zen.stroke];
    float ax, ay;
    zenPoint(k, max(0.0f, zen.u - 2 / zenLength(k)), 0, ax, ay);
    float dx = zen.x - ax, dy = zen.y - ay, far = hypotf(dx, dy);
    if (far < 0.1f) dx = 1, dy = 0, far = 1;
    dx /= far;
    dy /= far;
    int mx = x + lroundf(dx * 14), my = y + lroundf(dy * 11);  // the mascot walks ahead, pulling
    uint16_t wood = s.color565(150, 100, 60);
    for (int k = 0; k < Z(1); k++) {
      s.drawLine(Z(x), Z(y) + k, Z(mx), Z(my - 3) + k, wood);
      s.drawLine(Z(x - dy * 3), Z(y + dx * 3) + k, Z(x + dy * 3), Z(y - dx * 3) + k, wood);
    }
    zenMascot(s, mx, my, false, legs, ARMS_DOWN);
    return;
  }
  if (zen.phase == ZEN_DONE) {
    zenMascot(s, x, y, true, 0, ARMS_SALUTE);
    return;
  }
  bool carrying = zen.phase == ZEN_CARRY;
  zenMascot(s, x, zen.phase == ZEN_SET ? y + 1 : y, zen.phase == ZEN_SET, legs, carrying ? ARMS_UP : ARMS_DOWN);
  if ((carrying || zen.phase == ZEN_SET) && zen.placed < zen.rockCount) {
    const ZenRock &k = zen.rocks[zen.placed];
    float lift = carrying ? k.r + 9 : (k.r + 9) * zen.timer / 1.2f;
    zenRockAt(s, x, y - lift, k.r, k.shade);
  }
}
