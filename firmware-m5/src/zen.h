// The zen garden screensaver, seen from above: the mascot carries in one to nine round rocks, rakes shapes
// around them and fills the rest of the sand with lines, salutes, and begins another.
//
// It is not an animation that loops: it moves slowly, only while it is on screen, and carries on where it
// stopped, even after the board has been unplugged. Only the plan is saved; the sand is raked again from it.
// The raked sand is kept in a small 4-colour picture (16 KB, only while this screensaver is in use).
#pragma once

// The sand fills the picture. A tall screen and a wide one each keep their own garden.
#define ZEN_W (W * 3 / 2)
#define ZEN_H (VIEW_H * 3 / 2)
static const float ZK = 2 / 3.0f;  // pixels per unit
static const char *zenKey() { return tall() ? "zenp" : "zen"; }
static const int MAX_ROCKS = 9, MAX_STROKES = 40;
static const float SALUTE_FOR = 20;   // seconds, before the next garden
static const uint8_t ZEN_FORMAT = 2;  // of what is saved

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

static float zenRandom(float low, float high) { return low + (esp_random() % 10001) / 10000.0f * (high - low); }

static void zenSave() {
  if (!zen.planned) return;
  zen.format = ZEN_FORMAT;
  prefs.putBytes(zenKey(), static_cast<ZenSaved *>(&zen), sizeof(ZenSaved));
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
  int number = (int)(s.at / 13);
  float along = (number % 2 ? 1 - u : u) * (length + 16) - 8;  // back and forth, like a field being ploughed
  float across = s.at + o + zen.wave * sinf(along / 19);
  x = zen.upright ? across : along;
  y = zen.upright ? along : across;
}

static float zenLength(const ZenStroke &s) {
  if (s.rock < 0) return (zen.upright ? ZEN_H : ZEN_W) + 16;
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

// Rake from `from` to `to` along a stroke: four grooves, each a shadow with a lit edge below.
static void zenGroove(const ZenStroke &s, float from, float to) {
  int steps = max(1, (int)((to - from) * zenLength(s) / 3) + 1);
  for (float o : {-4.5f, -1.5f, 1.5f, 4.5f}) {
    float px, py;
    zenPoint(s, from, o, px, py);
    for (int i = 1; i <= steps; i++) {
      float x, y;
      zenPoint(s, from + (to - from) * i / steps, o, x, y);
      if (!zenBlocked(s, x, y)) {
        zen.sand->drawLine(px * ZK, py * ZK + 2, x * ZK, y * ZK + 2, 2);
        zen.sand->drawLine(px * ZK, py * ZK + 1, x * ZK, y * ZK + 1, 1);
        zen.sand->drawLine(px * ZK, py * ZK, x * ZK, y * ZK, 1);
      }
      px = x;
      py = y;
    }
  }
}

static void zenSmooth() {
  if (!zen.sand) return;
  zen.sand->fillScreen(0);
  for (int i = 0; i < 2800; i++) zen.sand->drawPixel(noise(i, 31) * W, noise(i, 32) * VIEW_H, 3);  // grains, always the same
}

static void zenEnter() {  // the mascot comes in from the side nearest to where the next rock goes
  const ZenRock &k = zen.rocks[zen.placed];
  zen.x = k.x < ZEN_W / 2 ? -30 : ZEN_W + 30;
  zen.y = k.y;
  zen.phase = ZEN_CARRY;
}

// Which shape surrounds the rocks, and which way the lines run.
static void zenStyle() {
  const int shapes[] = {0, 0, 4, 6, 8};
  zen.sides = shapes[esp_random() % 5];
  zen.turn = zen.sides == 4 ? (esp_random() % 2 ? 0 : PI / 4) : zenRandom(0, TWO_PI);
  zen.upright = esp_random() % 3 == 0;
  zen.wave = esp_random() % 2 ? zenRandom(2.5f, 4.5f) : 0;
  zen.rockCount = zen.strokeCount = zen.placed = zen.stroke = 0;
  zen.u = 0;
  zen.planned = true;
}

// A rock somewhere: the fewer there are, the bigger they and their shapes can be.
static ZenRock zenRock(int among) {
  ZenRock k;
  k.r = among == 1 ? zenRandom(16, 22) : among < 6 ? zenRandom(9, 14) : zenRandom(7, 11);
  float stretch = zen.sides ? 1 / cosf(PI / zen.sides) : 1;  // corners reach further than sides
  k.keep = (k.r + 8 + (zen.rings - 1) * 12 + 6) * stretch;
  k.x = zenRandom(k.r + 14, ZEN_W - k.r - 14);
  k.y = zenRandom(k.r + 20, ZEN_H - k.r - 14);
  k.shade = esp_random() % 3;
  return k;
}

// What to rake, once the rocks are known: rings around each, then lines everywhere else.
static void zenStrokes() {
  zen.strokeCount = 0;
  for (int i = 0; i < zen.rockCount; i++)
    for (int ring = 0; ring < zen.rings; ring++) zen.strokes[zen.strokeCount++] = {(int8_t)i, zen.rocks[i].r + 8 + ring * 12};
  for (float at = 7; at < (zen.upright ? ZEN_W : ZEN_H) && zen.strokeCount < MAX_STROKES; at += 13)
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
    if (count == 1) k.x = zenRandom(100, ZEN_W - 100), k.y = zenRandom(80, ZEN_H - 80);
    bool free = true, roomy = attempt < 600;
    for (int i = 0; i < zen.rockCount; i++) {
      float apart = roomy ? k.keep + zen.rocks[i].keep : k.r + zen.rocks[i].r + 18;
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
      if (zenWalk(zen.rocks[zen.placed].x, zen.rocks[zen.placed].y, 42 * dt)) {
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
      if (zenWalk(zen.x < ZEN_W / 2 ? -30 : ZEN_W + 30, zen.y, 55 * dt)) {
        if (zen.placed < zen.rockCount) zenEnter();
        else zen.phase = ZEN_GO;
      }
      break;
    case ZEN_GO: {
      float x, y;
      zenPoint(zen.strokes[zen.stroke], 0, 0, x, y);
      if (zenWalk(x, y, 60 * dt)) {
        zen.phase = ZEN_RAKE;
        zen.u = 0;
      }
      break;
    }
    case ZEN_RAKE: {
      const ZenStroke &s = zen.strokes[zen.stroke];
      float next = min(1.0f, zen.u + (s.rock >= 0 ? 22 : 36) * dt / zenLength(s));
      zenGroove(s, zen.u, next);
      zen.u = next;
      zenPoint(s, next, 0, zen.x, zen.y);
      if (next >= 1) zen.phase = ++zen.stroke < zen.strokeCount ? ZEN_GO : ZEN_HOME;
      break;
    }
    case ZEN_HOME:
      if (zenWalk(ZEN_W - 34, ZEN_H - 54, 42 * dt)) {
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
  if (prefs.getBytesLength(zenKey()) != sizeof(was) || prefs.getBytes(zenKey(), &was, sizeof(was)) != sizeof(was)) return;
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
  if (!zen.sand->createSprite(W, VIEW_H) || !zen.sand->createPalette()) {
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

static int zp(float v) { return lroundf(v * ZK); }

static void zenRockAt(LGFX_Sprite &s, int top, float x, float y, float r, int shade) {
  const uint8_t grey[3][3] = {{112, 114, 118}, {134, 128, 122}, {88, 94, 104}};
  const uint8_t *g = grey[shade % 3];
  s.fillEllipse(zp(x + 2), zp(y + r * 0.45f) - top, zp(r + 2), zp(r * 0.75f), s.color565(168, 142, 106));  // shadow
  s.fillCircle(zp(x), zp(y) - top, zp(r), s.color565(g[0], g[1], g[2]));
  s.fillCircle(zp(x - r * 0.25f), zp(y - r * 0.28f) - top, zp(r * 0.58f), s.color565(g[0] + 22, g[1] + 22, g[2] + 22));
  s.fillCircle(zp(x - r * 0.38f), zp(y - r * 0.42f) - top, zp(r * 0.2f), s.color565(g[0] + 56, g[1] + 56, g[2] + 56));
}

enum ZenArms { ARMS_DOWN, ARMS_UP, ARMS_SALUTE };

// The mascot at half the size of the other scenes, standing with its feet just below (x, y).
static void zenMascot(LGFX_Sprite &s, int top, int x, int y, bool happy, int legs, ZenArms arms) {
  uint16_t body = s.color565(217, 119, 87), shade = s.color565(168, 84, 60), eye = s.color565(30, 20, 16);
  auto rect = [&](int rx, int ry, int w, int h, uint16_t c) { s.fillRect(zp(rx), zp(ry) - top, zp(w), max(1, zp(h)), c); };
  s.fillRoundRect(zp(x - 13), zp(y - 16) - top, zp(26), zp(18), zp(3), body);
  rect(x - 12, y, 24, 2, shade);
  rect(x - 18, y - (arms == ARMS_UP ? 18 : 9), 6, 6, body);
  if (arms == ARMS_SALUTE) {  // waving
    int lift = millis() / 250 % 2 ? 22 : 18;
    s.drawWideLine(zp(x + 12), zp(y - 10) - top, zp(x + 18), zp(y - lift + 2) - top, 3.3f, body);
    rect(x + 15, y - lift - 3, 7, 6, body);
  } else {
    rect(x + 12, y - (arms == ARMS_UP ? 18 : 9), 6, 6, body);
  }
  const int lx[] = {-11, -6, 4, 9};
  for (int i = 0; i < 4; i++) rect(x + lx[i], y + 2, 3, 5 - (legs && (i + legs) % 2 ? 2 : 0), shade);
  for (int ex : {x - 8, x + 5}) {
    if (happy) {
      s.drawLine(zp(ex - 1), zp(y - 8) - top, zp(ex + 1), zp(y - 11) - top, eye);
      s.drawLine(zp(ex + 1), zp(y - 11) - top, zp(ex + 3), zp(y - 8) - top, eye);
    } else
      rect(ex, y - 12, 3, millis() % 5000 < 160 ? 1 : 5, eye);
  }
}

// The rows [top, top + band height) of the garden.
static void drawZen(LGFX_Sprite &s, int top) {
  zen.sand->pushSprite(&s, 0, -top);
  for (int i = 0; i < zen.rockCount; i++) {
    const ZenRock &k = zen.rocks[i];
    if (i < zen.placed) zenRockAt(s, top, k.x, k.y, k.r, k.shade);
    else s.drawCircle(zp(k.x), zp(k.y) - top, zp(k.r), s.color565(140, 112, 80));  // on its way
  }
  int x = lroundf(zen.x), y = lroundf(zen.y);
  int legs = zen.phase == ZEN_SET || zen.phase == ZEN_DONE ? 0 : 1 + millis() / 280 % 2;
  if (zen.phase == ZEN_RAKE) {
    const ZenStroke &k = zen.strokes[zen.stroke];
    float ax, ay;
    zenPoint(k, max(0.0f, zen.u - 4 / zenLength(k)), 0, ax, ay);
    float dx = zen.x - ax, dy = zen.y - ay, far = hypotf(dx, dy);
    if (far < 0.1f) dx = 1, dy = 0, far = 1;
    dx /= far;
    dy /= far;
    int mx = x + lroundf(dx * 30), my = y + lroundf(dy * 24);  // the mascot walks ahead, pulling
    uint16_t wood = s.color565(150, 100, 60);
    s.drawWideLine(zp(x), zp(y) - top, zp(mx), zp(my - 6) - top, 1.6f, wood);
    s.drawWideLine(zp(x - dy * 7), zp(y + dx * 7) - top, zp(x + dy * 7), zp(y - dx * 7) - top, 2.4f, wood);
    zenMascot(s, top, mx, my, false, legs, ARMS_DOWN);
    return;
  }
  if (zen.phase == ZEN_DONE) {
    zenMascot(s, top, x, y, true, 0, ARMS_SALUTE);
    return;
  }
  bool carrying = zen.phase == ZEN_CARRY;
  zenMascot(s, top, x, zen.phase == ZEN_SET ? y + 2 : y, zen.phase == ZEN_SET, legs, carrying ? ARMS_UP : ARMS_DOWN);
  if ((carrying || zen.phase == ZEN_SET) && zen.placed < zen.rockCount) {
    const ZenRock &k = zen.rocks[zen.placed];
    float lift = carrying ? k.r + 17 : (k.r + 17) * zen.timer / 1.2f;
    zenRockAt(s, top, x, y - lift, k.r, k.shade);
  }
}
