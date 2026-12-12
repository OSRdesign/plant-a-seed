// The garden page, drawn with the same pen as the screensaver scenes (scenes.h): a round-leaved tree that
// follows the season, soft hills, a drifting cloud, the gardener. State and visitors come from garden.h.
// Included after garden.h and scenes.h.
#pragma once

static void paintGarden(const Garden &g, uint32_t date, int hour, uint32_t hold) {
  uint32_t dt = date ? date : g.lastDay;
  int month = dt / 100 % 100, day = dt % 100;
  if (!month) month = 12;
  bool winter = month == 12 || month <= 2, spring = month >= 3 && month <= 5, autumn = month >= 9 && month <= 11;
  bool night = hour < 7 || hour >= 20;
  bool dusk = !night && (hour < 9 || hour >= 18);
  uint32_t now = millis();

  Ink d{canvas};
  RGB up = night ? RGB{8, 10, 34} : dusk ? RGB{150, 100, 150} : winter ? RGB{120, 140, 175} : RGB{85, 150, 225};
  RGB low = night ? RGB{32, 38, 82} : dusk ? RGB{250, 170, 120} : winter ? RGB{175, 190, 212} : RGB{165, 215, 245};
  d.sky(up, low);
  if (night) {
    for (int i = 0; i < 30; i++)
      if ((now / 600 + i) % 9) d.dot(noise(i, 8) * 160, noise(i, 18) * 36, 1, WHITE_C);
    d.circle(144, 12, 7, {240, 240, 210});
    d.circle(147, 10, 6, mix(up, low, 0.2f));  // a crescent
  } else {
    float sunY = dusk ? 26 : 12;
    d.circle(144, sunY, 9, mix(low, {255, 225, 110}, 0.35f));
    d.circle(144, sunY, 7, {255, 225, 110});
    if (!winter) {
      float cx = wrapf(20 + now / 450.0f, 210) - 25;
      d.ellipse(cx, 25, 13, 4, dusk ? RGB{255, 220, 205} : RGB{244, 250, 255});
      d.ellipse(cx + 8, 22, 8, 5, dusk ? RGB{255, 220, 205} : RGB{244, 250, 255});
    }
  }

  d.dim = night ? 0.45f : 0;
  RGB ground = winter ? RGB{225, 232, 245} : autumn ? RGB{150, 130, 60} : RGB{80, 150, 70};
  for (int i = -1; i < 4; i++) d.ellipse(i * 58 + 20, 70, 40, 14, mix(ground, low, 0.35f));
  d.rect(0, 64, 160, 18, ground);
  for (int i = 0; i < 22; i++) {  // grass tufts, and flowers outside winter
    float gx = i * 29 % 160, gy = 66 + i * 5 % 13;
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
    sceneTree(d, 10 + i * 14 + (i > 1 ? 102 : 0), 0.447f, young);

  const int treeX = 104;
  if (g.planted) {
    if (g.days <= 1) d.ellipse(treeX, 64, 6, 2, WOOD_C);  // just a seed under a little mound
    else sceneTree(d, treeX, sqrtf(min<uint32_t>(g.days, FULL_GROWN) / (float)FULL_GROWN), season_);
    drawVisitors(treeX, g.days, g.trees, month, day, night);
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
  canvas.setTextColor(night || !winter ? TFT_WHITE : rgb(30, 40, 70));
  canvas.setCursor(3, 3);
  if (!g.planted) {
    d.circle(85, 56, 2, YELLOW_C);  // the seed, held out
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
