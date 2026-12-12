// The five screensaver scenes of sprites/make_savers.py, drawn live at 160x80 (the CYD's scenes.h, at 1x).
// `f` counts in tenths of a second like the original frames, but is continuous here. Spoilers below.
#pragma once

static const int SCENE_COUNT = 5;

struct RGB {
  float r, g, b;
};

static RGB mix(RGB a, RGB b, float k) {
  k = constrain(k, 0.0f, 1.0f);
  return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k};
}
static float span(float f, float a, float b) { return constrain((f - a) / (b - a), 0.0f, 1.0f); }
// noise() comes from zen.h, which is included first.
static float wrapf(float v, float m) {
  v = fmodf(v, m);
  return v < 0 ? v + m : v;
}

static const RGB BODY_C = {217, 119, 87}, SHADE_C = {168, 84, 60}, EYE_C = {30, 20, 16}, WHITE_C = {255, 255, 255},
                 GREY_C = {140, 148, 162}, BLUE_C = {90, 170, 255}, YELLOW_C = {255, 214, 64},
                 GREEN_C = {90, 220, 120}, RED_C = {255, 80, 80}, PINK_C = {255, 150, 205}, WOOD_C = {110, 70, 45};

enum Eyes { OPEN, CLOSED, HAPPY };

struct Ink {
  LGFX_Sprite &s;
  float dim;  // 0..1: how far everything drawn from now on is pulled towards the night colour
  uint16_t c(RGB v) const {
    if (dim > 0) v = mix(v, {8, 10, 34}, dim);
    return s.color565((int)v.r, (int)v.g, (int)v.b);
  }
  float ox, oy;  // where the world's (0, 0) is on the canvas: a portrait canvas looks at a window of the scene
  float z;       // canvas pixels per world pixel: 1 on the dongle, 2 on the T-Display, where everything is drawn at full size
  int sx(float x) const { return lroundf((x + ox) * z); }
  int sy(float y) const { return lroundf((y + oy) * z); }
  int n(float v) const { return lroundf(v * z); }  // a length
  float left() const { return -ox; }  // the world's edges as the canvas sees them
  float top() const { return -oy; }
  float w() const { return s.width() / z; }
  float h() const { return s.height() / z; }
  float right() const { return s.width() / z - ox; }
  float bottom() const { return s.height() / z - oy; }
  void rect(float x, float y, float w, float h, RGB col) { s.fillRect(sx(x), sy(y), max(1, n(w)), max(1, n(h)), c(col)); }
  void soft(float x, float y, float w, float h, float r, RGB col) { s.fillRoundRect(sx(x), sy(y), n(w), n(h), n(r), c(col)); }
  void circle(float x, float y, float r, RGB col) { s.fillCircle(sx(x), sy(y), n(r), c(col)); }
  void ring(float x, float y, float r, RGB col) { s.drawCircle(sx(x), sy(y), n(r), c(col)); }
  void ellipse(float x, float y, float rx, float ry, RGB col) { s.fillEllipse(sx(x), sy(y), n(rx), n(ry), c(col)); }
  void dot(float x, float y, int size, RGB col) { s.fillRect(sx(x), sy(y), max(1, n(size)), max(1, n(size)), c(col)); }
  void tri(float x0, float y0, float x1, float y1, float x2, float y2, RGB col) {
    s.fillTriangle(sx(x0), sy(y0), sx(x1), sy(y1), sx(x2), sy(y2), c(col));
  }
  void line(float x, float y, float x2, float y2, float thick, RGB col) {
    s.drawWideLine(sx(x), sy(y), sx(x2), sy(y2), max(1.0f, thick * z), c(col));
  }
  void sky(RGB up, RGB down) {  // a soft gradient over the whole picture
    for (int row = 0; row < s.height(); row++) s.drawFastHLine(0, row, s.width(), c(mix(up, down, (row / z - oy + 22) / 85.0f)));
  }
  void stars(float f, int seed, int count, float speed, RGB col, float height) {  // speed: widths per 8 s
    for (int i = 0; i < count; i++) {
      float x = left() + wrapf(noise(i, seed) * w() - f * speed * 2, w());
      dot(x, top() + noise(i, seed + 1) * (height - top()), i % 7 ? 1 : 2, col);
    }
  }

  // The mascot, with its body's top-left corner at x, y (20x14 plus legs).
  void hero(float x, float y, Eyes eyes = OPEN, float look = 0, float armL = 0, float armR = 0, int legs = 0, float squash = 0) {
    float top_ = y + squash, h = 14 - squash;
    soft(x, top_, 20, h, 1.5f, BODY_C);
    rect(x + 0.5f, top_ + h - 2, 19, 2, SHADE_C);
    soft(x - 4, top_ + 5 + armL, 5, 4, 1, BODY_C);
    soft(x + 19, top_ + 5 + armR, 5, 4, 1, BODY_C);
    const float lx[] = {1, 5, 13, 17};
    for (int i = 0; i < 4; i++) rect(x + lx[i], top_ + h, 2, 4 - (legs && (i + legs) % 2 ? 1 : 0), SHADE_C);
    for (float ex : {x + 4 + look, x + 14 + look}) {
      float ey = top_ + 3;
      if (eyes == OPEN) {
        soft(ex, ey, 2, 4, 0.5f, EYE_C);
        dot(ex + 0.5f, ey + 0.5f, 1, WHITE_C);
      } else if (eyes == CLOSED) {
        rect(ex - 1, ey + 2, 4, 1, EYE_C);
      } else {
        line(ex - 1, ey + 3, ex + 1, ey + 1, 1, EYE_C);
        line(ex + 1, ey + 1, ex + 2.5f, ey + 3, 1, EYE_C);
      }
    }
  }
};

// ---- 1. staying long enough -------------------------------------------------
static const float SPACING = 116, SPOT = 100;

struct Season {
  bool bare;
  RGB leaf;
  float blossom, snow;
  bool fruit;
};

static Season season(float f) {
  const RGB summer = {60, 165, 80}, autumn = {225, 130, 40};
  if (f < 60) return {false, mix(PINK_C, summer, span(f, 40, 60)), 1 - span(f, 40, 60), 0, false};
  if (f < 166) return {false, mix(summer, autumn, span(f, 132, 148)), 0, 0, false};
  if (f < 190) return {true, autumn, 0, span(f, 166, 174), false};
  return {false, mix({130, 200, 110}, PINK_C, span(f, 192, 204)), span(f, 192, 204), 1 - span(f, 190, 196), false};
}

static void sceneTree(Ink &d, float x, float grown, Season s) {
  if (grown <= 0 || x < -40 || x > 200) return;
  float top = 64 - (4 + 26 * grown);
  d.line(x, 64, x, top, 1 + grown * 4, WOOD_C);
  if (grown < 0.25f) {
    d.ellipse(x - 2.5f, top - 0.5f, 3, 1.5f, {120, 210, 90});
    d.ellipse(x + 2.5f, top - 1.5f, 3, 1.5f, {120, 210, 90});
    return;
  }
  const float tips[4][2] = {{-16, -8}, {15, -10}, {-6, -18}, {7, -3}};
  for (auto &t : tips) d.line(x, top + 4, x + t[0] * grown, top + t[1] * grown, grown > 0.6f ? 2 : 1, WOOD_C);
  const float blobs[5][3] = {{-15, -8, 11}, {14, -9, 12}, {0, -18, 14}, {-4, -3, 12}, {8, -2, 9}};
  if (!s.bare) {
    for (auto &b : blobs) d.circle(x + b[0] * grown, top + b[1] * grown, b[2] * grown, s.leaf);
    for (int i = 0; i < 3; i++)
      d.circle(x + (blobs[i][0] - 3) * grown, top + (blobs[i][1] - 3) * grown, blobs[i][2] * grown * 0.5f, mix(s.leaf, WHITE_C, 0.18f));
    for (int i = 0; i < 34; i++) {
      const float *b = blobs[i % 5];
      float px = x + (b[0] + (noise(i, 7) * 2 - 1) * b[2] * 0.75f) * grown;
      float py = top + (b[1] + (noise(i, 9) * 2 - 1) * b[2] * 0.75f) * grown;
      if (s.blossom > i / 34.0f) d.circle(px, py, 1, i % 3 ? WHITE_C : PINK_C);
      else if (s.fruit && i % 4 == 0) d.circle(px, py, 1.5f, RED_C);
    }
  }
  if (s.snow > 0.5f)
    for (auto &t : tips) d.soft(x + t[0] * grown - 3, top + t[1] * grown - 2, 7, 2, 1, WHITE_C);
}

static void sceneTree(Ink &d, float x, float grown, float f) {
  Season s = season(f);
  s.fruit = f >= 90 && f < 132;
  sceneTree(d, x, grown, s);
}

static void sceneWish(Ink &d, float f) {
  bool waiting = f >= 48 && f < 96;
  float night = waiting ? (1 - cosf(span(f, 48, 96) * 3 * TWO_PI)) / 2 : 0;
  float cold = span(f, 160, 170) - span(f, 188, 198);
  RGB low = mix(mix({165, 215, 245}, {175, 190, 212}, cold), {32, 38, 82}, night);
  RGB high = mix(mix({85, 150, 225}, {120, 140, 175}, cold), {8, 10, 34}, night);
  d.sky(high, low);
  if (waiting) {
    if (night > 0.6f)
      for (int i = 0; i < 34; i++) d.dot(d.left() + noise(i, 8) * d.w(), d.top() + noise(i, 18) * (30 - d.top()), 1, WHITE_C);
    float arc = wrapf(span(f, 48, 96) * 3, 1);
    float x = d.left() + arc * (d.w() + 30) - 15, y = 34 - sinf(arc * PI) * 42;
    d.circle(x, y, 6, night > 0.5f ? RGB{240, 240, 210} : YELLOW_C);
  } else {
    d.circle(d.right() - 14, 10, 9, mix(low, {255, 225, 110}, 0.35f));
    d.circle(d.right() - 14, 10, 7, {255, 225, 110});
    if (cold < 0.3f) {
      float cx = wrapf(30 + f * 0.35f, 210) - 25;
      d.ellipse(cx, 6, 13, 5, {244, 250, 255});
      d.ellipse(cx + 8, 2, 8, 6, {244, 250, 255});
    }
  }

  float pan = SPACING * span(f, 210, 240);
  Season s = season(f);
  RGB ground = mix(mix({80, 150, 70}, {150, 130, 60}, span(f, 134, 150) - span(f, 188, 200)), {225, 232, 245}, s.snow);
  ground = mix(ground, {20, 40, 40}, night * 0.6f);
  for (int i = -1; i < 4; i++) d.ellipse(i * SPACING / 2 + 20 - wrapf(pan / 2, SPACING / 2), 70, 40, 14, mix(ground, low, 0.35f));
  d.rect(d.left(), 64, d.w(), d.bottom() - 62, ground);
  for (int i = 0; i < 22; i++) {
    float gx = wrapf(i * 29 % (int)SPACING - pan, SPACING);
    for (float base : {gx, gx + SPACING}) {
      float gy = 66 + i * 5 % 13;
      d.rect(base, gy, 0.5f, 2, mix(ground, {0, 0, 0}, 0.3f));
      if (i % 4 == 0 && s.snow < 0.1f) d.circle(base, gy - 0.5f, 1, i % 8 ? YELLOW_C : WHITE_C);
    }
  }

  float grown = span(f, 34, 96);
  sceneTree(d, SPOT - SPACING - pan, 1, f);  // the one planted last time
  sceneTree(d, SPOT - pan, grown, f);        // the one being planted now

  if (f >= 134 && f < 176)  // falling leaves
    for (int i = 0; i < 18; i++) {
      float age = f - 134 - i * 2;
      if (age < 0) continue;
      float y = min(30.0f + i % 4 * 5 + age * 2, 68.0f + i % 5 * 2);
      float x = SPOT - 26 + i * 37 % 52 + (y < 66 ? sinf(age / 2 + i) * 4 : 0);
      d.ellipse(x, y, 1.8f, 1, i % 2 ? RGB{225, 130, 40} : RGB{200, 80, 40});
    }
  if (f >= 164 && f < 192)  // snow
    for (int i = 0; i < 70; i++) {
      float x = d.left() + wrapf(i * 53 + sinf((f + i) / 4) * 3, d.w()), y = d.top() + wrapf(i * 31 + f * 2, d.h());
      d.dot(x, y, i % 3 ? 2 : 3, WHITE_C);
    }

  // the gardener
  float x = 62, y = 50, look = 1, armL = 0, armR = 0, squash = 0, bx = 0, by = 0;
  Eyes eyes = OPEN;
  int legs = 0;
  if (f < 14) {  // kneel and set the seed down
    float k = span(f, 2, 14);
    armR = k * 4;
    squash = k * 3;
    d.circle(86 + k * (SPOT - 86), 54 + k * 11, 2, YELLOW_C);
  } else if (f < 24) {  // pat the soil
    squash = 2;
    armR = fmodf(f, 4) < 2 ? 4 : 2;
    eyes = HAPPY;
    d.ellipse(SPOT, 64, 6, 2.5f, WOOD_C);
  } else if (f < 46) {  // water it
    armR = -2;
    d.soft(85, 49, 9, 8, 1.5f, GREY_C);
    d.line(93, 51, 99, 48, 2, GREY_C);
    for (int i = 0; i < 6; i++) {
      float age = wrapf(f + i * 1.7f, 10);
      d.ellipse(99 + age / 3, 49 + age * 1.6f, 0.6f, 1.2f, {60, 130, 235});
    }
  } else if (f < 96) {  // wait, day after day
    squash = 3;
    eyes = night > 0.6f ? CLOSED : OPEN;
  } else if (f < 132) {  // a visitor
    float k = span(f, 98, 112);
    bx = 10 + k * 60;
    by = 8 + k * 38 + (k < 1 ? sinf(f) * 3 : 0);
    squash = 3;
    eyes = k >= 1 ? HAPPY : OPEN;
    look = k >= 1 ? 0 : -1;
  } else if (f < 166) {
    squash = 3;
  } else if (f < 190) {  // stays through the winter
    x = 62 + (fmodf(f, 4) < 2 && f < 180 ? 0.5f : 0);
    squash = 3;
    eyes = f > 176 ? CLOSED : OPEN;
  } else if (f < 210) {  // spring: a new seed drifts down
    float k = span(f, 196, 208);
    eyes = HAPPY;
    armR = -4;
    squash = fmodf(f, 8) < 4 ? 1 : 0;
    if (f >= 196) d.circle(SPOT - 6 - k * 14 + sinf(k * 9) * 3, 28 + k * 24, 2, YELLOW_C);
  } else {  // carry it on
    legs = f < 238 ? 1 + (int)(f / 2) % 2 : 0;
    d.circle(86.5f, 54.5f, 2, YELLOW_C);
  }
  if (f < 2) d.circle(86.5f, 54.5f, 2, YELLOW_C);
  d.hero(x, y, eyes, look, armL, armR, legs, squash);
  if (f >= 166 && f < 192) {  // scarf
    float top = y + 8 + squash;
    d.soft(x - 0.5f, top, 21, 3, 1, RED_C);
    d.soft(x + 2, top + 2, 4, 7, 1, RED_C);
  }
  if (f >= 96 && f < 134) {  // the bird, which ends up on the gardener's head
    if (f >= 124) {
      bx = 70 + (f - 124) * 9;
      by = 46 - (f - 124) * 4;
    }
    bool flap = fmodf(f, 4) < 2 && (f < 112 || f >= 124);
    d.ellipse(bx, by + 2.5f, 3.5f, 2.8f, BLUE_C);
    d.dot(bx + 1.5f, by + 1, 2, EYE_C);
    d.tri(bx + 3, by + 1.5f, bx + 6, by + 2.5f, bx + 3, by + 3.5f, YELLOW_C);
    d.line(bx - 1, by + 2, bx - 5, flap ? by - 2 : by + 3.5f, 1.5f, WHITE_C);
  }
  if (f >= 200 && f < 214) {  // a little heart
    float hx = 70, hy = 40 - (f - 200) / 2;
    d.circle(hx + 1.8f, hy + 1.5f, 2, RED_C);
    d.circle(hx + 5, hy + 1.5f, 2, RED_C);
    d.tri(hx, hy + 2.3f, hx + 6.8f, hy + 2.3f, hx + 3.4f, hy + 6.5f, RED_C);
  }
}

// ---- spacewalk ----------------------------------------------------------------
static void sceneSpace(Ink &d, float f) {
  float t = f / 80;
  d.sky({3, 4, 16}, {18, 14, 46});
  d.stars(f, 1, 70, 1, {110, 110, 150}, 80);
  d.stars(f, 2, 28, 2, WHITE_C, 80);
  d.circle(d.left() + 14, 10, 6, {200, 150, 110});  // a far moon
  d.circle(d.left() + 12, 8, 2, {170, 125, 95});
  float pdx = d.right() - 16 - 144, pdy = d.bottom() - 2 - 78;  // the planet sits in the bottom right corner
  d.circle(144 + pdx, 78 + pdy, 35, {55, 70, 150});  // atmosphere, then the planet
  d.circle(144 + pdx, 78 + pdy, 32, {70, 105, 200});
  d.ellipse(131 + pdx, 58 + pdy, 9, 5, GREEN_C);
  d.ellipse(149 + pdx, 71 + pdy, 10, 5, GREEN_C);
  d.ellipse(124 + pdx, 74 + pdy, 5, 3, GREEN_C);
  d.ellipse(143 + pdx, 51 + pdy, 8, 2, {225, 235, 250});
  float rx = -30 + wrapf(t * 2, 1) * 230;  // a rocket flies past twice per loop
  d.tri(rx, 9, rx - 6 - fmodf(f, 3) * 2, 11, rx, 13, YELLOW_C);
  d.soft(rx, 8, 13, 6, 1, GREY_C);
  d.tri(rx + 12, 8, rx + 18, 11, rx + 12, 14, RED_C);
  d.tri(rx, 8, rx + 4, 8, rx - 2, 4, RED_C);
  d.circle(rx + 8, 11, 1.8f, BLUE_C);
  float x = 62 + sinf(t * TWO_PI) * 18, y = 32 + sinf(t * TWO_PI * 2) * 9;
  float mx = (x + d.left()) * 0.5f, my = y + 34 + sinf(t * TWO_PI * 3) * 6;  // tether, as a smooth curve
  float px = d.left(), py = d.bottom() - 4;
  for (int i = 1; i <= 12; i++) {
    float k = i / 12.0f, j = 1 - k;
    float nx = d.left() + 2 * j * k * (mx - d.left()) + k * k * (x - d.left()), ny = j * j * (d.bottom() - 4) + 2 * j * k * my + k * k * (y + 8);
    d.line(px, py, nx, ny, 1, GREY_C);
    px = nx;
    py = ny;
  }
  d.hero(x, y, f > 20 && f < 40 ? HAPPY : OPEN, 0, fmodf(f, 20) < 10 ? -3 : 2, fmodf(f, 20) < 10 ? 2 : -3);
  d.s.drawArc(d.sx(x + 10), d.sy(y + 6), d.n(16), d.n(15), 150, 30, d.c({210, 230, 255}));  // helmet
  d.line(x + 1, y - 4, x + 5, y - 7, 1, WHITE_C);
}

// ---- campfire -----------------------------------------------------------------
static void sceneCampfire(Ink &d, float f) {
  d.sky({4, 6, 22}, {26, 30, 62});
  for (int i = 0; i < 60; i++)
    if (((int)(f / 5) + i) % 7) d.dot(d.left() + noise(i, 3) * d.w(), d.top() + noise(i, 4) * (38 - d.top()), i % 9 ? 1 : 2, i % 3 ? WHITE_C : RGB{130, 130, 170});
  d.circle(d.right() - 21, 12, 7, {250, 240, 190});
  d.circle(d.right() - 17.5f, 9.5f, 6, {7, 9, 28});
  if (f >= 30 && f < 42) {  // shooting star
    float k = f - 30;
    d.line(d.left() + 20 + k * 7, 4 + k * 2, d.left() + 32 + k * 7, 8 + k * 2, 1, WHITE_C);
  }
  const float pines[][2] = {{6, 34}, {20, 24}, {33, 17}, {-28, 18}, {-14, 32}, {-2, 22}};  // from the left or (negative) right edge
  for (auto &p : pines) {
    float x = p[0] < 0 ? d.right() + p[0] : d.left() + p[0], h = p[1];
    d.tri(x - 9, 68, x, 68 - h, x + 9, 68, {18, 62, 46});
    d.tri(x - 7, 68 - h * 0.4f, x, 68 - h * 1.12f, x + 7, 68 - h * 0.4f, {22, 74, 54});
  }
  d.rect(d.left(), 68, d.w(), d.bottom() - 66, {40, 28, 20});
  float flick = sinf(f * 1.9f) * 2 + sinf(f * 3.1f);
  d.ellipse(80, 66, 28 + flick, 10, {62, 36, 24});  // glow
  d.ellipse(80, 66, 19 + flick, 7, {105, 52, 22});
  d.tri(68, 66, 74, 49 - flick, 80, 66, RED_C);
  d.tri(73, 66, 83, 42 + flick, 92, 66, RED_C);
  d.tri(71, 66, 79, 51 + flick, 89, 66, {255, 140, 50});
  d.tri(74, 66, 80, 56 - flick, 86, 66, YELLOW_C);
  d.line(68, 68, 92, 64, 3, SHADE_C);
  d.line(68, 64, 92, 68, 3, SHADE_C);
  for (int i = 0; i < 12; i++) {  // sparks
    float age = wrapf(f * 2 + i * 13.3f, 52);
    d.dot(77 + i % 4 * 3 + sinf(age / 4 + i) * 4, 48 - age, age < 20 ? 2 : 1, age < 26 ? YELLOW_C : RED_C);
  }
  float toast = fmodf(f, 40) / 40;
  bool eating = fmodf(f, 40) >= 34;
  d.hero(36, 50, eating ? HAPPY : OPEN, 1, 0, -1);
  if (!eating) {
    d.line(59, 54, 74, 48, 1, GREY_C);
    d.soft(73, 45, 6, 6, 2, {255, 250 - toast * 130, 235 - toast * 180});
  }
  d.hero(108, 50 + sinf(f / 20 * TWO_PI) * 0.5f, CLOSED, -1);
  for (int i = 0; i < 2; i++) {  // the friend dozes off
    float age = wrapf(f + i * 20, 40);
    float x = 130 + age / 5, y = 46 - age / 2, k = 2.5f + age / 20;
    d.line(x, y, x + k, y, 1, BLUE_C);
    d.line(x + k, y, x, y + k, 1, BLUE_C);
    d.line(x, y + k, x + k, y + k, 1, BLUE_C);
  }
}

// ---- bug hunt -----------------------------------------------------------------
static void sceneBugHunt(Ink &d, float f) {
  d.sky({12, 10, 40}, {70, 52, 96});
  d.stars(f, 4, 36, 1, {150, 150, 190}, 36);
  d.circle(40, 12, 8, {245, 225, 190});
  for (int i = 0; i < 3; i++) d.ellipse(wrapf(i * 80 - f * 1.5f + 40, 240) - 40, 70, 45, 28, {34, 48, 78});
  for (int i = 0; i < 3; i++) d.ellipse(wrapf(i * 80 - f * 3, 240) - 25, 71, 35, 19, {25, 72, 62});
  d.rect(d.left(), 66, d.w(), d.bottom() - 64, {60, 66, 78});
  d.rect(d.left(), 66, d.w(), 1, GREY_C);
  for (int i = 0; i < 9; i++) d.soft(wrapf(i * 20 - f * 4, 180) - 10, 72, 8, 1.5f, 0.5f, GREY_C);
  float jump = 0;
  for (int start : {0, 40}) {  // two bugs per loop, each meets the hero at x = 34
    float bx = 34 + wrapf(start + 20 - f, 80) * 4;
    if (bx > 200) bx -= 320;
    float dist = bx - 34;
    if (fabsf(dist) < 40) jump = 26 * cosf(dist / 40 * HALF_PI);
    float wiggle = (int)f % 2 * 2 - 1;
    for (int k : {-3, 1, 5}) d.line(bx + k, 63, bx + k + wiggle, 66, 1, GREEN_C);
    d.ellipse(bx, 61, 6.5f, 4.5f, GREEN_C);
    d.circle(bx - 6, 61, 3.2f, {40, 150, 80});
    d.dot(bx - 8, 59.5f, 2, RED_C);
    d.line(bx - 7, 58, bx - 10, 54, 1, GREEN_C);
  }
  d.ellipse(34, 67, 11 - jump / 4, 1.5f, {40, 44, 54});  // shadow
  int step = (int)f % 2;
  d.hero(24, 49 - jump, jump > 18 ? HAPPY : OPEN, 1, jump > 1 ? -5 : (step ? -2 : 2), jump > 1 ? -5 : (step ? 2 : -2),
         jump > 1 ? 0 : 1 + step);
  int score = (int)f / 8;
  for (int i = 0; i < 10; i++) d.soft(d.right() - 54 + i * 5, d.top() + 4, 3, 5, 0.5f, i < score ? YELLOW_C : RGB{60, 66, 90});
}

// ---- deep dive ----------------------------------------------------------------
static void sceneDive(Ink &d, float f) {
  float t = f / 80;
  d.sky({22, 92, 140}, {4, 22, 54});
  for (int i = 0; i < 3; i++) {  // light from above
    float x = 30 + i * 45 + sinf(t * TWO_PI + i * 2) * 8;
    d.tri(x, d.top(), x + 7, d.top(), x - 7, 26 - i * 4, mix({22, 92, 140}, {130, 205, 235}, 0.22f - i * 0.04f));
  }
  d.rect(d.left(), 70, d.w(), d.bottom() - 68, {150, 125, 80});
  for (int i = 0; i < 7; i++) d.ellipse(d.left() + i * 26 + 6, 70, 13, 2 + i % 3, {150, 125, 80});
  const float weeds[] = {8, 18, 30, -32, -20, -10};  // from the left or (negative) right edge
  for (int i = 0; i < 6; i++) {
    float wx = weeds[i] < 0 ? d.right() + weeds[i] : d.left() + weeds[i];
    float px = wx, py = 72;
    for (float y = 68; y > 36 + i % 3 * 8; y -= 4) {
      float x = wx + sinf(t * TWO_PI * 2 + y / 7 + i) * 3;
      d.line(px, py, x, y, 2, i % 2 ? RGB{40, 140, 80} : RGB{30, 112, 72});
      px = x;
      py = y;
    }
  }
  const float fishY[] = {14, 34, 56, 24};
  const float speed[] = {1, -1, 2, -1};
  const RGB colour[] = {YELLOW_C, PINK_C, {255, 150, 60}, {120, 220, 220}};
  for (int i = 0; i < 4; i++) {
    float x = wrapf(i * 70 + f * speed[i] * 2.5f, 200) - 20, y = fishY[i] + sinf(t * TWO_PI * 2 + i) * 1.5f;
    float s = speed[i] > 0 ? 1 : -1, flap = 3 + sinf(f * 2.5f + i);
    d.tri(x - 4 * s, y, x - 11 * s, y - flap, x - 11 * s, y + flap, colour[i]);
    d.ellipse(x, y, 6.5f, 4.2f, colour[i]);
    d.circle(x + 3 * s, y - 1, 1.3f, WHITE_C);
    d.dot(x + 3 * s, y - 1.5f, 2, EYE_C);
  }
  float x = 70 + sinf(t * TWO_PI) * 28, y = 34 + sinf(t * TWO_PI * 3) * 5;
  d.hero(x, y, OPEN, cosf(t * TWO_PI) > 0 ? 1 : -1, fmodf(f, 16) < 8 ? -2 : 2, fmodf(f, 16) < 8 ? 2 : -2, 1 + (int)(f / 3) % 2);
  d.s.drawRoundRect(d.sx(x + 2), d.sy(y + 1), d.n(17), d.n(8), d.n(3), d.c(YELLOW_C));  // diving mask
  d.line(x + 21, y + 6, x + 22, y - 6, 1, YELLOW_C);
  d.line(x + 22, y - 6, x + 19, y - 8, 1, YELLOW_C);
  for (int i = 0; i < 9; i++) {
    float age = wrapf(f + i * 17.8f, 40);
    d.ring(x + 20 + sinf(age / 3 + i) * 3, y - 8 - age * 1.3f, 1 + age / 14, {170, 220, 255});
  }
}

// Draw a scene, `ms` after it began.
static void drawScene(LGFX_Sprite &s, int scene, uint32_t ms) {
  const float window[] = {45, 40, 28, 10, 30};  // portrait: which 80 columns of the scene to show
  bool tall = s.height() > s.width();
  float z = s.width() >= 300 || s.height() >= 300 ? 2.0f : 1.0f;  // the T-Display canvas is 320x170 or 170x320
  Ink d{s, 0, tall ? -window[scene % 5] : 0, tall ? 36.0f : 0.0f, z};
  float f = wrapf(ms / 100.0f, scene == 0 ? 240 : 80);
  switch (scene) {
    case 0: sceneWish(d, f); break;
    case 1: sceneSpace(d, f); break;
    case 2: sceneCampfire(d, f); break;
    case 3: sceneBugHunt(d, f); break;
    default: sceneDive(d, f); break;
  }
}
