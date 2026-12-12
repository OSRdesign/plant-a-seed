// The garden page, drawn with the same pen as the screensaver scenes (scenes.h): a round-leaved tree that
// follows the season, soft hills, a drifting cloud, the gardener. State comes from garden.h.
// On a portrait canvas (80x160) the camera looks at a window of the garden, with more sky above and ground below.
// Included after garden.h and scenes.h.
#pragma once

// Things that turn up as the tree gets older. Spoilers.
static void gardenVisitors(Ink &d, float x, uint32_t days, uint32_t trees, int month, int day, bool night) {
  uint32_t now = millis();
  float g = sqrtf(min<uint32_t>(days, FULL_GROWN) / (float)FULL_GROWN);
  float top = 64 - (3 + 30 * g);
  uint32_t age = trees ? FULL_GROWN : days;  // after the first tree, everyone keeps coming
  bool winter = month == 12 || month <= 2;
  if (age >= 7 && !night) {  // a small bird
    float bx = x + 17 * g, by = top - 10 * g - 5 - (now / 900 % 5 == 0);
    d.ellipse(bx, by, 3, 2, winter ? RGB{200, 70, 50} : BLUE_C);
    d.dot(bx + 2, by - 1, 1, {0, 0, 0});
    d.dot(bx + 4, by, 1, YELLOW_C);
  }
  if (age >= 21 && days >= 21) {  // a nest
    d.ellipse(x - 10 * g, top - 2 * g, 5, 2, {170, 130, 70});
    d.dot(x - 10 * g - 2, top - 2 * g - 3, 2, WHITE_C);
  }
  if (age >= 33 && night)  // fireflies
    for (int i = 0; i < 6; i++) {
      float t = now / 1400.0f + i * 1.9f;
      if (sinf(t * 2.3f) > -0.3f) d.dot(x - 5 + sinf(t * 0.7f + i) * 40, 40 + cosf(t) * 18, 2, {230, 255, 120});
    }
  if (days >= 55) {  // a swing
    float sx = x - 20 + sinf(now / 700.0f) * 3;
    d.line(x - 17, top, sx - 3, 56, 1, {190, 170, 130});
    d.line(x - 11, top, sx + 3, 56, 1, {190, 170, 130});
    d.rect(sx - 4, 56, 9, 2, {170, 110, 60});
  }
  if (days >= 75 && night) {  // a lantern
    d.circle(x + 14, top + 8, 4, {255, 160, 60});
    d.line(x + 14, top, x + 14, top + 4, 1, {190, 170, 130});
  }
  if (month == 12 && day >= 21 && days >= 2) {  // a star for the end of the year
    float y = days < 5 ? top - 8 : top - 17 * g - 14 * g - 3;
    y = max(4.0f, y);
    d.rect(x - 1, y - 3, 3, 7, YELLOW_C);
    d.rect(x - 3, y - 1, 7, 3, YELLOW_C);
  }
}

static void paintGarden(const Garden &g, uint32_t date, int hour, uint32_t hold) {
  uint32_t dt = date ? date : g.lastDay;
  int month = dt / 100 % 100, day = dt % 100;
  if (!month) month = 12;
  bool winter = month == 12 || month <= 2, spring = month >= 3 && month <= 5, autumn = month >= 9 && month <= 11;
  bool night = hour < 7 || hour >= 20;
  bool dusk = !night && (hour < 9 || hour >= 18);
  uint32_t now = millis();

  bool tall = canvas.height() > canvas.width();  // portrait: a window of the garden, centred on the gardener and the tree
  float z = canvas.width() >= 300 || canvas.height() >= 300 ? 2.0f : 1.0f;  // full size on the T-Display
  Ink d{canvas, 0, tall ? -50.0f : 0.0f, tall ? 36.0f : 0.0f, z};
  RGB up = night ? RGB{8, 10, 34} : dusk ? RGB{150, 100, 150} : winter ? RGB{120, 140, 175} : RGB{85, 150, 225};
  RGB low = night ? RGB{32, 38, 82} : dusk ? RGB{250, 170, 120} : winter ? RGB{175, 190, 212} : RGB{165, 215, 245};
  d.sky(up, low);
  float skyX = d.right() - 16, skyY = tall ? -12 : 12;  // sun or moon
  if (night) {
    for (int i = 0; i < (tall ? 40 : 30); i++)
      if ((now / 600 + i) % 9) d.dot(d.left() + noise(i, 8) * d.w(), d.top() + noise(i, 18) * (36 - d.top()), 1, WHITE_C);
    d.circle(skyX, skyY, 7, {240, 240, 210});
    d.circle(skyX + 3, skyY - 2, 6, mix(up, low, 0.2f));  // a crescent
  } else {
    float sunY = skyY + (dusk ? 14 : 0);
    d.circle(skyX, sunY, 9, mix(low, {255, 225, 110}, 0.35f));
    d.circle(skyX, sunY, 7, {255, 225, 110});
    if (!winter) {
      float cx = d.left() + wrapf(20 + now / 450.0f, d.w() + 50) - 25, cy = tall ? 2 : 25;
      RGB cloud = dusk ? RGB{255, 220, 205} : RGB{244, 250, 255};
      d.ellipse(cx, cy, 13, 4, cloud);
      d.ellipse(cx + 8, cy - 3, 8, 5, cloud);
    }
  }

  d.dim = night ? 0.45f : 0;
  RGB ground = winter ? RGB{225, 232, 245} : autumn ? RGB{150, 130, 60} : RGB{80, 150, 70};
  for (int i = -1; i < 4; i++) d.ellipse(d.left() + i * 58 + 20, 70, 40, 14, mix(ground, low, 0.35f));
  d.rect(d.left(), 64, d.w(), d.bottom() - 62, ground);
  for (int i = 0; i < (tall ? 40 : 22); i++) {  // grass tufts, and flowers outside winter
    float gx = d.left() + i * 29 % (int)d.w(), gy = tall ? 66 + i * 11 % (int)(d.bottom() - 69) : 66 + i * 5 % 13;
    d.rect(gx, gy, 0.5f, 2, mix(ground, {0, 0, 0}, 0.3f));
    if (i % 4 == 0 && !winter && !autumn) d.circle(gx, gy - 0.5f, 1, i % 8 ? YELLOW_C : WHITE_C);
  }

  Season season_{};
  season_.bare = winter;
  season_.leaf = winter ? RGB{225, 130, 40} : autumn ? RGB{225, 130, 40} : spring ? RGB{130, 200, 110} : RGB{60, 165, 80};
  season_.blossom = spring && g.days >= 10 ? 1 : 0;
  season_.snow = winter ? 1 : 0;
  season_.fruit = !spring && !winter && !autumn && g.days >= 45;
  Season young = season_;
  young.blossom = spring ? 1 : 0;
  for (uint32_t i = 0; i < g.trees && i < 4; i++)  // the orchard behind
    sceneTree(d, tall ? 58 + i * 11 : 10 + i * 14 + (i > 1 ? 102 : 0), 0.447f, young);

  const int treeX = 104;
  if (g.planted) {
    if (g.days <= 1) d.ellipse(treeX, 64, 6, 2, WOOD_C);  // just a seed under a little mound
    else sceneTree(d, treeX, sqrtf(min<uint32_t>(g.days, FULL_GROWN) / (float)FULL_GROWN), season_);
    gardenVisitors(d, treeX, g.days, g.trees, month, day, night);
  }

  bool celebrate = now - plantedAt < 8000 && plantedAt;
  bool watering = !celebrate && wateredAt && now - wateredAt < 20000;
  bool asleep = night && !celebrate && !watering && g.planted;
  bool blink = now % 4000 < 150;
  Eyes eyes = asleep || blink ? CLOSED : celebrate || watering ? HAPPY : OPEN;
  float hop = celebrate && now / 250 % 2 ? -4 : 0;
  if (watering) {
    d.soft(82, 49, 9, 8, 1.5f, GREY_C);
    d.line(90, 51, 96, 48, 2, GREY_C);
    for (int i = 0; i < 4; i++) d.ellipse(97 + i * 1.2f, 52 + (now / 60 + i * 3) % 12, 0.6f, 1.2f, {60, 130, 235});
  }
  d.hero(56, 48 + hop, eyes, 1, 0, watering ? -2 : 0, 0, asleep ? 2 : 0);
  d.dim = 0;

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(night || !winter ? TFT_WHITE : canvas.color565(30, 40, 70));
  canvas.setTextSize(z);
  canvas.setCursor(d.n(3), d.n(3));
  uint16_t gold = canvas.color565(255, 214, 64);
  if (!g.planted) {
    d.circle(85, 56, 2, YELLOW_C);  // the seed, held out
    canvas.print(date ? (tall ? "hold to\nplant" : "hold to plant") : (tall ? "waiting\nfor the PC" : "waiting for the PC"));
    if (hold) canvas.fillRect(d.n(3), d.n(tall ? 25 : 14), d.n(min<uint32_t>(tall ? 60 : 78, hold * (tall ? 60 : 78) / 1500)), d.n(3), gold);
  } else if (celebrate) {
    canvas.print("planted!");
  } else if (g.trees) {
    canvas.printf(tall ? "tree %lu\nday %lu" : "tree %lu, day %lu", (unsigned long)(g.trees + 1), (unsigned long)g.days);
  } else {
    canvas.printf("day %lu", (unsigned long)g.days);
  }
}
