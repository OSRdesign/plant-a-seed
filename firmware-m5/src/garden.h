// The garden on the big screen: the same tree and the same rules as firmware/src/garden.h,
// drawn at 320x204. Included by main.cpp after prefs and sdOk.
//
// The state is kept on the SD card (/garden.txt) and mirrored in the chip's own storage.
// The drawing works in the small dongle's coordinates, doubled, with 36 more rows of sky.
#pragma once

static const int FULL_GROWN = 90;

static struct Garden {
  uint32_t planted = 0, lastDay = 0;  // dates as yyyymmdd
  uint32_t days = 0, trees = 0;       // days of the current tree, trees already grown
} garden;
static uint32_t today = 0;
static int hourNow = 12;
static uint32_t plantedAt = 0, wateredAt = 0;
static int jarCount = 0;     // notes from Claude (see main.cpp)
static bool jarNew = false;  // one of them has not been read

static uint32_t age(const Garden &g) { return g.trees * 1000 + g.days; }

// ---------------------------------------------------------------- time-lapse
// Nothing is recorded: a tree is drawn from its day count, so any past day can be drawn again. The dates in
// between are spread evenly from planting to the last visit, which is what gives the seasons.

static bool replaying = false;

static long dayNumber(uint32_t date) {  // days since a fixed point, from yyyymmdd
  long y = date / 10000, m = date / 100 % 100, d = date % 100;
  y -= m <= 2;
  long yoe = y % 400, doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  return y / 400 * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}

static uint32_t dateNumber(long z) {  // and back
  long era = z / 146097, doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  long d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
  return (yoe + era * 400 + (m <= 2)) * 10000 + m * 100 + d;
}

// How many days the garden has lived, over all its trees.
static uint32_t grownDays(const Garden &g) { return g.planted ? g.trees * FULL_GROWN + g.days : 0; }

// The garden as it was on its k-th day (1 to grownDays), and about when that was.
static Garden pastGarden(const Garden &g, uint32_t k, uint32_t &date) {
  Garden then = g;
  then.trees = (k - 1) / FULL_GROWN;
  then.days = (k - 1) % FULL_GROWN + 1;
  uint32_t total = grownDays(g);
  long first = dayNumber(g.planted), last = dayNumber(g.lastDay);
  date = dateNumber(first + (total > 1 ? (long)((int64_t)(last - first) * (k - 1) / (total - 1)) : 0));
  return then;
}

static bool parseGarden(const String &s, Garden &g) {
  unsigned long a, b, c, d;
  if (sscanf(s.c_str(), "%lu %lu %lu %lu", &a, &b, &c, &d) != 4 || !a) return false;
  g.planted = a;
  g.lastDay = b;
  g.days = c;
  g.trees = d;
  return true;
}

static void saveGarden() {
  char line[64];
  snprintf(line, sizeof(line), "%lu %lu %lu %lu", (unsigned long)garden.planted, (unsigned long)garden.lastDay,
           (unsigned long)garden.days, (unsigned long)garden.trees);
  prefs.putString("garden", line);
  if (!sdOk) return;
  File f = CARD.open("/garden.txt", FILE_WRITE);
  if (f) {
    f.print(line);
    f.close();
  }
}

// Keep whichever copy has grown further.
static void loadGarden() {
  Garden g;
  if (parseGarden(prefs.getString("garden", ""), g) && age(g) > age(garden)) garden = g;
  if (!sdOk) return;
  File f = CARD.open("/garden.txt");
  if (f) {
    if (parseGarden(f.readString(), g) && age(g) > age(garden)) garden = g;
    f.close();
  }
}

static void plantSeed() {
  garden.planted = garden.lastDay = today;
  garden.days = 1;
  plantedAt = millis();
  saveGarden();
}

static void gardenDate(uint32_t date, int hour, bool visited) {
  today = date;
  hourNow = hour;
  if (!garden.planted || !visited || date <= garden.lastDay) return;
  garden.lastDay = date;
  if (++garden.days > FULL_GROWN) {
    garden.trees++;
    garden.days = 1;
  }
  wateredAt = millis();
  saveGarden();
}

// ---------------------------------------------------------------- drawing

#define PLANT_X ((W - PLANT_W) / 2)
static const int PLANT_Y = 20, PLANT_W = 120, PLANT_H = 28;  // the button, in pixels
static const uint32_t PLANT_HOLD = 1500;

// Screen sizes below are 3/4 pixels, as for the pages.
static int G(int v) { return v * 2 / 3; }

// One horizontal band of the scene. Coordinates are the dongle's 160x80 (floats welcome).
struct Brush {
  LGFX_Sprite &s;
  int top;  // screen row of the band's first line
  int mid;  // the unit in the middle of the screen
  // upright the picture is drawn bigger, around the gardener and the tree, with the ground raised
  static float k() { return tall() ? 1.65f : unit(); }
  static int sx(float x) { return lroundf(x * k()); }  // a length
  int X(float x) const { return sx(x - mid) + W / 2; }  // a place
  int sy(float y) const { return sx(y - 84 - (tall() ? 22 : 0)) + VIEW_H - top; }
  uint16_t rgb(int r, int g, int b) const { return s.color565(r, g, b); }
  void rect(float x, float y, float w, float h, uint16_t c) { s.fillRect(X(x), sy(y), sx(w), sx(h), c); }
  void soft(float x, float y, float w, float h, float r, uint16_t c) { s.fillRoundRect(X(x), sy(y), sx(w), sx(h), sx(r), c); }
  void circle(float x, float y, float r, uint16_t c) { s.fillCircle(X(x), sy(y), sx(r), c); }
  void ellipse(float x, float y, float rx, float ry, uint16_t c) { s.fillEllipse(X(x), sy(y), sx(rx), sx(ry), c); }
  void line(float x, float y, float x2, float y2, float thick, uint16_t c) {
    for (int i = 0; i < sx(thick); i++) s.drawLine(X(x) + i, sy(y), X(x2) + i, sy(y2), c);
  }
};

static void gardener(Brush &b, int x, int y, bool happy, bool asleep, uint32_t now) {
  uint16_t body = b.rgb(217, 119, 87), shade = b.rgb(168, 84, 60), eye = b.rgb(30, 20, 16);
  b.soft(x, y, 20, 12, 1.5f, body);
  b.rect(x, y + 10, 20, 2, shade);
  b.soft(x - 4, y + 4, 5, 4, 1, body);
  b.soft(x + 19, y + 4, 5, 4, 1, body);
  for (int lx : {1, 5, 13, 17}) b.rect(x + lx, y + 12, 2, 3, shade);
  for (int ex : {5, 15}) {
    if (asleep || now % 4000 < 150)
      b.rect(x + ex - 1, y + 4, 4, 1, eye);
    else if (happy) {
      b.line(x + ex - 1, y + 4.5f, x + ex + 1, y + 2.5f, 1, eye);
      b.line(x + ex + 1, y + 2.5f, x + ex + 2.5f, y + 4.5f, 1, eye);
    } else
      b.soft(x + ex, y + 2, 2, 4, 0.5f, eye);
  }
}

static void drawTree(Brush &b, int x, uint32_t days, int month, bool night) {
  if (days <= 1) {  // just a seed under a little mound
    b.ellipse(x, 64, 6, 2, b.rgb(110, 70, 45));
    return;
  }
  bool winter = month == 12 || month <= 2, spring = month >= 3 && month <= 5;
  bool autumn = month >= 9 && month <= 11;
  float g = sqrtf(min<uint32_t>(days, FULL_GROWN) / (float)FULL_GROWN);
  float top = 64 - (3 + 30 * g);
  uint16_t wood = b.rgb(110, 70, 45);
  float width = 1 + g * 4;
  b.soft(x - width / 2, top, width, 64 - top, 0.5f, wood);

  if (days < 5) {  // a sprout
    b.ellipse(x - 3, top, 3, 1.5f, b.rgb(120, 210, 90));
    b.ellipse(x + 3, top - 1, 3, 1.5f, b.rgb(120, 210, 90));
    return;
  }
  const int tips[4][2] = {{-18, -8}, {17, -10}, {-6, -20}, {8, -3}};
  for (auto &t : tips) b.line(x, top + 4, x + t[0] * g, top + t[1] * g, 0.5f + g, wood);

  if (winter) {
    for (auto &t : tips) b.soft(x + t[0] * g - 2, top + t[1] * g - 1, 5, 1.5f, 0.5f, TFT_WHITE);
    return;
  }
  uint16_t leaf = autumn ? b.rgb(225, 130, 40) : spring ? b.rgb(130, 200, 110) : b.rgb(60, 165, 80);
  uint16_t light = autumn ? b.rgb(245, 165, 60) : spring ? b.rgb(165, 225, 135) : b.rgb(90, 190, 100);
  if (night) {
    leaf = autumn ? b.rgb(130, 75, 30) : b.rgb(35, 95, 55);
    light = autumn ? b.rgb(155, 95, 40) : b.rgb(50, 118, 70);
  }
  const int blobs[5][3] = {{-15, -8, 11}, {14, -9, 12}, {0, -17, 14}, {-4, -3, 12}, {8, -2, 9}};
  for (auto &k : blobs) b.circle(x + k[0] * g, top + k[1] * g, max(2.0f, k[2] * g), leaf);
  for (int i = 0; i < 3; i++)
    b.circle(x + (blobs[i][0] - 3) * g, top + (blobs[i][1] - 3) * g, max(1.0f, blobs[i][2] * g * 0.5f), light);
  for (int i = 0; i < 22; i++) {  // blossom in spring, fruit on a grown tree in summer
    const int *k = blobs[i % 5];
    float px = x + (k[0] + (i * 7 % 11 - 5)) * g, py = top + (k[1] + (i * 5 % 9 - 4)) * g;
    if (spring && days >= 10)
      b.circle(px, py, 1, i % 3 ? b.rgb(255, 170, 205) : TFT_WHITE);
    else if (!spring && !autumn && days >= 45 && i % 4 == 0)
      b.circle(px, py, 1.5f, b.rgb(255, 80, 80));
  }
}

static void drawVisitors(Brush &b, int x, uint32_t days, uint32_t trees, int month, int day, bool night, uint32_t now) {
  float g = sqrtf(min<uint32_t>(days, FULL_GROWN) / (float)FULL_GROWN);
  float top = 64 - (3 + 30 * g);
  uint32_t age = trees ? FULL_GROWN : days;
  if (age >= 7 && !night) {  // a small bird
    float bx = x + 17 * g, by = top - 10 * g - 5 - (now / 900 % 5 == 0);
    b.ellipse(bx, by, 3, 2, month == 12 || month <= 2 ? b.rgb(200, 70, 50) : b.rgb(40, 110, 220));
    b.circle(bx + 2, by - 0.5f, 0.5f, TFT_BLACK);
    b.line(bx + 3, by, bx + 5, by + 0.5f, 0.5f, b.rgb(255, 214, 64));
  }
  if (age >= 21 && days >= 21) {  // a nest
    b.ellipse(x - 10 * g, top - 2 * g, 5, 2, b.rgb(170, 130, 70));
    b.circle(x - 10 * g - 1, top - 2 * g - 2, 1.2f, TFT_WHITE);
  }
  if (age >= 33 && night) {  // fireflies
    for (int i = 0; i < 6; i++) {
      float t = now / 1400.0f + i * 1.9f;
      if (sinf(t * 2.3f) > -0.3f)
        b.circle(x - 5 + sinf(t * 0.7f + i) * 40, 40 + cosf(t) * 18, 0.8f, b.rgb(230, 255, 120));
    }
  }
  if (days >= 55) {  // a swing
    float sx = x - 20 + sinf(now / 700.0f) * 3;
    b.line(x - 17, top, sx - 3, 56, 0.5f, b.rgb(190, 170, 130));
    b.line(x - 11, top, sx + 3, 56, 0.5f, b.rgb(190, 170, 130));
    b.soft(sx - 4, 56, 9, 2, 0.5f, b.rgb(170, 110, 60));
  }
  if (days >= 75 && night) {  // a lantern
    b.circle(x + 14, top + 8, 4, b.rgb(255, 160, 60));
    b.line(x + 14, top, x + 14, top + 4, 0.5f, b.rgb(190, 170, 130));
  }
  if (month == 12 && day >= 21 && days >= 2) {  // a star for the end of the year
    float y = days < 5 ? top - 8 : top - 31 * g - 3;
    y = max(-8.0f, y);
    b.soft(x - 1, y - 3, 2, 7, 1, b.rgb(255, 214, 64));
    b.soft(x - 3.5f, y - 0.5f, 7, 2, 1, b.rgb(255, 214, 64));
  }
}

// The jar of notes, in the bottom right corner once there is something in it. Screen coordinates.
#define JAR_X (W - G(38))
#define JAR_Y (VIEW_H - G(tall() ? 84 : 46))  // upright it sits above the day label

static void drawJar(Brush &b) {
  const int x = JAR_X, y = JAR_Y - b.top;
  b.s.fillRoundRect(x, y + G(6), G(30), G(36), G(8), b.rgb(176, 214, 226));
  b.s.drawRoundRect(x, y + G(6), G(30), G(36), G(8), b.rgb(70, 110, 130));
  b.s.fillRect(x + G(4), y, G(22), G(7), b.rgb(170, 110, 60));
  for (int i = 0; i < jarCount && i < 5; i++) {  // a slip of paper for each of the first five
    const int px = x + G(4 + (i % 2) * 11 + (i == 4) * 5), py = y + G(31 - (i / 2) * 9);
    b.s.fillRect(px, py, G(11), G(7), i % 2 ? b.rgb(255, 214, 190) : b.rgb(255, 246, 214));
    b.s.drawFastHLine(px + G(2), py + G(3), G(7), b.rgb(150, 130, 100));
  }
  b.s.drawFastVLine(x + G(4), y + G(12), G(16), TFT_WHITE);  // the shine
  if (jarNew) b.s.fillCircle(x + G(28), y + G(7), G(5), b.rgb(255, 214, 64));
}

// Draw the rows [top, top + band height) of the garden into the sprite.
static void drawGarden(LGFX_Sprite &s, int top, const Garden &g, uint32_t date, int hour, uint32_t hold, uint32_t now) {
  Brush b{s, top, !tall() ? 80 : g.planted || g.trees ? 90 : 73};
  uint32_t d = date ? date : g.lastDay;
  int month = d / 100 % 100, day = d % 100;
  if (!month) month = 12;
  bool winter = month == 12 || month <= 2, autumn = month >= 9 && month <= 11;
  bool night = hour < 7 || hour >= 20;
  bool dusk = !night && (hour < 9 || hour >= 18);

  const int in = tall() ? 136 - (b.mid - 24) : 0, up = tall() ? -4 : -16;  // the sun and moon, on a narrow and tall screen
  s.fillScreen(night ? b.rgb(16, 26, 51) : dusk ? b.rgb(230, 150, 120) : winter ? b.rgb(140, 165, 200) : b.rgb(143, 203, 234));
  if (night) {
    for (int i = 0; i < 34; i++) {  // scattered: each star's place is the same every time, but follows no pattern
      uint32_t h = (i + 1) * 2654435761u;
      h = (h ^ (h >> 15)) * 2246822519u;
      h = (h ^ (h >> 13)) * 3266489917u;
      h ^= h >> 16;
      if ((now / 600 + i) % 9) s.fillRect((h & 0xFFFF) % W, (h >> 16) % (VIEW_H - (tall() ? 90 : G(94))) - top, i % 5 ? 1 : 2, i % 5 ? 1 : 2, TFT_WHITE);
    }
    b.circle(138 - in, -2 - up, 8, b.rgb(245, 233, 184));
    b.circle(134 - in, -5 - up, 7, b.rgb(16, 26, 51));
  } else {
    b.circle(136 - in, (dusk ? 14 : 0) - up, 9, b.rgb(255, 226, 122));
    if (!dusk) {
      float drift = now % 160000 / 800.0f;
      float cx = fmodf(30 + drift, 200) - 20;
      b.ellipse(cx, 4 - up, 14, 5, b.rgb(244, 250, 255));
      b.ellipse(cx + 9, 1 - up, 9, 6, b.rgb(244, 250, 255));
    }
  }
  uint16_t far = winter ? (night ? b.rgb(90, 105, 135) : b.rgb(200, 212, 232))
                 : autumn ? b.rgb(170, 145, 80)
                          : (night ? b.rgb(30, 58, 53) : b.rgb(125, 187, 106));
  uint16_t ground = winter ? (night ? b.rgb(120, 135, 165) : b.rgb(225, 232, 245))
                    : autumn ? (night ? b.rgb(95, 82, 45) : b.rgb(150, 130, 60))
                             : (night ? b.rgb(42, 74, 56) : b.rgb(84, 154, 80));
  b.ellipse(30, 78, 90, 24, far);
  b.ellipse(150, 76, 80, 20, far);
  b.ellipse(80, 90, 150, 29, ground);
  b.rect(0, 70, 160, 14 + (tall() ? 22 : 0), ground);

  for (uint32_t i = 0; i < g.trees && i < 4; i++) {  // the orchard behind
    const int upright[] = {84, 128, 118, 94};
    drawTree(b, tall() ? upright[i] : 10 + i * 14 + (i > 1 ? 102 : 0), 18, month, night);
  }

  const int treeX = 104;
  if (g.planted) {
    drawTree(b, treeX, g.days, month, night);
    drawVisitors(b, treeX, g.days, g.trees, month, day, night, now);
  }

  bool celebrate = plantedAt && now - plantedAt < 8000;
  bool watering = !celebrate && wateredAt && now - wateredAt < 20000;
  gardener(b, 56, 51 + (celebrate && now / 250 % 2 ? -4 : 0), celebrate || watering,
           night && !celebrate && !watering && g.planted, now);
  if (watering) {
    b.soft(80, 52, 8, 6, 1, b.rgb(120, 128, 140));
    for (int i = 0; i < 4; i++) b.rect(90 + i * 3, 54 + (now / 60 + i * 3) % 10, 1, 2, b.rgb(60, 130, 235));
  }

  s.setTextDatum(middle_center);
  if (!g.planted) {
    b.circle(85, 56, 2.5f, b.rgb(224, 176, 96));  // the seed, held out
    s.setFont(&fonts::DejaVu9);
    s.setTextColor(night ? TFT_WHITE : b.rgb(20, 30, 50));
    s.drawString(date ? "One seed. Come back." : tall() ? "Waiting for the PC" : "Waiting for the computer", W / 2, G(22) - top);
    if (date) {
      const int y = PLANT_Y - top;
      s.fillRoundRect(PLANT_X, y, PLANT_W, PLANT_H, PLANT_H / 2, b.rgb(217, 119, 87));
      if (hold) {
        int w = min<uint32_t>(PLANT_W, hold * PLANT_W / PLANT_HOLD);
        if (w >= PLANT_H) s.fillRoundRect(PLANT_X, y, w, PLANT_H, PLANT_H / 2, b.rgb(255, 214, 64));
        else s.fillCircle(PLANT_X + PLANT_H / 2, y + PLANT_H / 2, w / 2, b.rgb(255, 214, 64));
      }
      s.setTextColor(b.rgb(14, 17, 22));
      s.drawString("Hold to plant", W / 2, y + PLANT_H / 2);
    }
  } else {
    char label[32];
    if (celebrate) snprintf(label, sizeof(label), "Planted!");
    else if (g.trees) snprintf(label, sizeof(label), "Tree %lu, day %lu", (unsigned long)(g.trees + 1), (unsigned long)g.days);
    else snprintf(label, sizeof(label), "Day %lu", (unsigned long)g.days);
    s.setFont(&fonts::DejaVu9);
    int text = s.textWidth(label) + G(22);
    bool play = !replaying && !celebrate && grownDays(g) > 1;  // a tap on the label replays the days
    s.fillRoundRect(G(8), VIEW_H - G(34) - top, text + (play ? G(14) : 0), G(26), G(13), b.rgb(14, 17, 22));
    s.setTextColor(TFT_WHITE);
    s.drawString(label, G(8) + text / 2, VIEW_H - G(21) - top);
    if (play) s.fillTriangle(text + G(4), VIEW_H - G(27) - top, text + G(4), VIEW_H - G(15) - top, text + G(14), VIEW_H - G(21) - top, b.rgb(217, 119, 87));
  }
  s.setTextDatum(top_left);
  if (jarCount && !replaying) drawJar(b);
}
