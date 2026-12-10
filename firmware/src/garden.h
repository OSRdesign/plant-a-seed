// The garden: one tree that grows with the days spent here, following the real seasons.
// Nothing dies and nothing resets. Included by main.cpp after canvas, prefs, W, H and sdOk.
//
// The state is kept on the SD card (/garden.txt) and mirrored in the chip's own storage, so
// neither a reflash nor a missing card loses it. The date comes from the PC.
#pragma once

static const int FULL_GROWN = 90;  // visit days before a tree drops the next seed

static struct Garden {
  uint32_t planted = 0, lastDay = 0;  // dates as yyyymmdd
  uint32_t days = 0, trees = 0;       // days of the current tree, trees already grown
} garden;
static uint32_t today = 0;
static int hourNow = 12;
static uint32_t plantedAt = 0, wateredAt = 0;  // millis, for the little celebrations

static uint32_t age(const Garden &g) { return g.trees * 1000 + g.days; }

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
  File f = SD_MMC.open("/garden.txt", FILE_WRITE);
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
  File f = SD_MMC.open("/garden.txt");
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

// Called with what the PC says: the date, the hour, and whether Claude was used today.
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

static uint16_t rgb(int r, int g, int b) { return canvas.color565(r, g, b); }

static void gardener(int x, int y, bool happy, bool asleep) {
  uint16_t body = rgb(217, 119, 87), shade = rgb(168, 84, 60), eye = rgb(30, 20, 16);
  canvas.fillRect(x, y, 20, 12, body);
  canvas.fillRect(x, y + 10, 20, 2, shade);
  canvas.fillRect(x - 4, y + 4, 4, 4, body);
  canvas.fillRect(x + 20, y + 4, 4, 4, body);
  for (int lx : {1, 5, 13, 17}) canvas.fillRect(x + lx, y + 12, 2, 3, shade);
  for (int ex : {5, 15}) {
    if (asleep || millis() % 4000 < 150)
      canvas.fillRect(x + ex - 1, y + 4, 4, 1, eye);
    else if (happy) {
      canvas.drawPixel(x + ex - 1, y + 4, eye);
      canvas.fillRect(x + ex, y + 3, 2, 1, eye);
      canvas.drawPixel(x + ex + 2, y + 4, eye);
    } else
      canvas.fillRect(x + ex, y + 2, 2, 4, eye);
  }
}

static void drawTree(int x, uint32_t days, int month, bool night) {
  if (days <= 1) {  // just a seed under a little mound
    canvas.fillEllipse(x, 64, 6, 2, rgb(110, 70, 45));
    return;
  }
  bool winter = month == 12 || month <= 2, spring = month >= 3 && month <= 5;
  bool autumn = month >= 9 && month <= 11;
  float g = sqrtf(min<uint32_t>(days, FULL_GROWN) / (float)FULL_GROWN);
  int top = 64 - (int)(3 + 30 * g);
  uint16_t wood = rgb(110, 70, 45);
  int width = 1 + (int)(g * 4);
  canvas.fillRect(x - width / 2, top, width, 64 - top, wood);

  if (days < 5) {  // a sprout
    canvas.fillEllipse(x - 3, top, 3, 1, rgb(120, 210, 90));
    canvas.fillEllipse(x + 3, top - 1, 3, 1, rgb(120, 210, 90));
    return;
  }
  const int tips[4][2] = {{-18, -8}, {17, -10}, {-6, -20}, {8, -3}};
  for (auto &t : tips) canvas.drawLine(x, top + 4, x + (int)(t[0] * g), top + (int)(t[1] * g), wood);

  if (winter) {
    for (auto &t : tips) canvas.fillRect(x + (int)(t[0] * g) - 2, top + (int)(t[1] * g) - 1, 5, 1, TFT_WHITE);
    return;
  }
  uint16_t leaf = autumn ? rgb(225, 130, 40) : spring ? rgb(130, 200, 110) : rgb(60, 165, 80);
  if (night) leaf = autumn ? rgb(130, 75, 30) : rgb(35, 95, 55);
  const int blobs[5][3] = {{-15, -8, 11}, {14, -9, 12}, {0, -17, 14}, {-4, -3, 12}, {8, -2, 9}};
  for (auto &b : blobs)
    canvas.fillCircle(x + (int)(b[0] * g), top + (int)(b[1] * g), max(2, (int)(b[2] * g)), leaf);
  for (int i = 0; i < 22; i++) {  // blossom in spring, fruit on a grown tree in summer
    const int *b = blobs[i % 5];
    int px = x + (int)((b[0] + (i * 7 % 11 - 5)) * g), py = top + (int)((b[1] + (i * 5 % 9 - 4)) * g);
    if (spring && days >= 10)
      canvas.fillRect(px, py, 2, 2, i % 3 ? rgb(255, 170, 205) : TFT_WHITE);
    else if (!spring && !autumn && days >= 45 && i % 4 == 0)
      canvas.fillRect(px, py, 2, 2, rgb(255, 80, 80));
  }
}

// Things that turn up as the tree gets older. Spoilers.
static void drawVisitors(int x, uint32_t days, uint32_t trees, int month, int day, bool night) {
  float g = sqrtf(min<uint32_t>(days, FULL_GROWN) / (float)FULL_GROWN);
  int top = 64 - (int)(3 + 30 * g);
  uint32_t age = trees ? FULL_GROWN : days;  // after the first tree, everyone keeps coming
  if (age >= 7 && !night) {                  // a small bird
    int bx = x + (int)(17 * g), by = top - (int)(10 * g) - 5 - (millis() / 900 % 5 == 0);
    canvas.fillEllipse(bx, by, 3, 2, month == 12 || month <= 2 ? rgb(200, 70, 50) : rgb(90, 170, 255));
    canvas.drawPixel(bx + 2, by - 1, TFT_BLACK);
    canvas.drawPixel(bx + 4, by, rgb(255, 214, 64));
  }
  if (age >= 21 && days >= 21) {  // a nest
    canvas.fillEllipse(x - (int)(10 * g), top - (int)(2 * g), 5, 2, rgb(170, 130, 70));
    canvas.fillRect(x - (int)(10 * g) - 2, top - (int)(2 * g) - 3, 2, 2, TFT_WHITE);
  }
  if (age >= 33 && night) {  // fireflies
    for (int i = 0; i < 6; i++) {
      float t = millis() / 1400.0f + i * 1.9f;
      if (sinf(t * 2.3f) > -0.3f)
        canvas.fillRect(x - 5 + (int)(sinf(t * 0.7f + i) * 40), 40 + (int)(cosf(t) * 18), 2, 2, rgb(230, 255, 120));
    }
  }
  if (days >= 55) {  // a swing
    int sx = x - 20 + (int)(sinf(millis() / 700.0f) * 3);
    canvas.drawLine(x - 17, top, sx - 3, 56, rgb(190, 170, 130));
    canvas.drawLine(x - 11, top, sx + 3, 56, rgb(190, 170, 130));
    canvas.fillRect(sx - 4, 56, 9, 2, rgb(170, 110, 60));
  }
  if (days >= 75 && night) {  // a lantern
    canvas.fillCircle(x + 14, top + 8, 4, rgb(255, 160, 60));
    canvas.drawLine(x + 14, top, x + 14, top + 4, rgb(190, 170, 130));
  }
  if (month == 12 && day >= 21 && days >= 2) {  // a star for the end of the year
    int y = days < 5 ? top - 8 : top - (int)(17 * g) - (int)(14 * g) - 3;
    y = max(4, y);
    canvas.fillRect(x - 1, y - 3, 3, 7, rgb(255, 214, 64));
    canvas.fillRect(x - 3, y - 1, 7, 3, rgb(255, 214, 64));
  }
}

static void drawGarden(const Garden &g, uint32_t date, int hour, uint32_t hold) {
  uint32_t d = date ? date : g.lastDay;
  int month = d / 100 % 100, day = d % 100;
  if (!month) month = 12;
  bool winter = month == 12 || month <= 2;
  bool night = hour < 7 || hour >= 20;
  bool dusk = !night && (hour < 9 || hour >= 18);

  canvas.fillScreen(night ? rgb(14, 18, 48) : dusk ? rgb(230, 150, 120) : winter ? rgb(140, 165, 200) : rgb(110, 175, 235));
  if (night) {
    for (int i = 0; i < 24; i++)
      if ((millis() / 600 + i) % 9) canvas.drawPixel(i * 67 % W, i * 29 % 40, TFT_WHITE);
    canvas.fillCircle(144, 12, 6, rgb(240, 240, 210));
  } else {
    canvas.fillCircle(144, dusk ? 24 : 12, 6, rgb(255, 225, 110));
  }
  uint16_t ground = winter ? (night ? rgb(120, 135, 165) : rgb(225, 232, 245))
                    : month >= 9 && month <= 11 ? rgb(150, 130, 60)
                                                : rgb(80, 150, 70);
  canvas.fillRect(0, 64, W, 16, ground);

  for (uint32_t i = 0; i < g.trees && i < 4; i++)  // the orchard behind
    drawTree(10 + i * 14 + (i > 1 ? 102 : 0), 18, month, night);

  const int treeX = 104;
  if (g.planted) {
    drawTree(treeX, g.days, month, night);
    drawVisitors(treeX, g.days, g.trees, month, day, night);
  }

  bool celebrate = millis() - plantedAt < 8000 && plantedAt;
  bool watering = !celebrate && wateredAt && millis() - wateredAt < 20000;
  gardener(56, 51 + (celebrate && millis() / 250 % 2 ? -4 : 0), celebrate || watering,
           night && !celebrate && !watering && g.planted);
  if (watering) {
    canvas.fillRect(80, 52, 8, 6, rgb(120, 128, 140));
    for (int i = 0; i < 4; i++) canvas.fillRect(90 + i * 3, 54 + (millis() / 60 + i * 3) % 10, 1, 2, rgb(25, 70, 190));
  }

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(night || !winter ? TFT_WHITE : rgb(30, 40, 70));
  canvas.setCursor(3, 3);
  if (!g.planted) {
    canvas.fillCircle(85, 56, 2, rgb(255, 214, 64));  // the seed, held out
    canvas.print(date ? "hold to plant" : "waiting for the PC");
    if (hold) canvas.fillRect(3, 14, min<uint32_t>(78, hold * 78 / 1500), 3, rgb(255, 214, 64));
  } else if (celebrate) {
    canvas.print("planted!");
  } else if (g.trees) {
    canvas.printf("tree %lu, day %lu", (unsigned long)(g.trees + 1), (unsigned long)g.days);
  } else {
    canvas.printf("day %lu", (unsigned long)g.days);
  }
}
