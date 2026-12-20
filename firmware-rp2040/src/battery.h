// The battery. Included by main.cpp after prefs and board.h.
//
// What the Waveshare board can tell us: the battery's voltage, always (its pin sits on the battery itself, also while
// charging). What it cannot: whether the charger is charging, since that signal only drives the green light.
// So "plugged in" is known for sure with a computer (USB traffic) and guessed from a jump of the voltage with a plain
// charger. The percent is read off the usual single-cell curve.
#pragma once

static struct Battery {
  int mv = 0, pct = -1;  // pct -1: no battery seen
  bool usb = false;      // a computer is on the cable
  bool charger = false;  // the voltage jumped up: probably a plain charger
  bool simulated = false;  // BATSIM, for tests and pictures
  int lastPct = -1;        // what is remembered
  float filt = 0;
  uint32_t sampled = 0, dropAt = 0;
} bat;

static bool batPlugged() { return bat.usb || bat.charger; }

static int batPercent(int mv) {
  static const int pts[][2] = {{3300, 0}, {3500, 8}, {3600, 18}, {3700, 35}, {3800, 55}, {3900, 72}, {4000, 85}, {4100, 94}, {4180, 100}};
  if (mv <= pts[0][0]) return 0;
  for (int i = 1; i < 9; i++)
    if (mv <= pts[i][0]) return pts[i - 1][1] + (pts[i][1] - pts[i - 1][1]) * (mv - pts[i - 1][0]) / (pts[i][0] - pts[i - 1][0]);
  return 100;
}

static void batRemember() {
  if (bat.pct >= 0 && bat.pct != bat.lastPct && (bat.lastPct < 0 || abs(bat.pct - bat.lastPct) >= 3 || bat.pct == 100)) {
    bat.lastPct = bat.pct;
    prefs.putChar("batpct", bat.pct);
  }
}

// Calibration: tapped once the charger's green light is out, so this is full. The only way to know.
static void batFull() {
  bat.pct = bat.lastPct = 100;
  prefs.putChar("batpct", 100);
}

static void batSample() {
  uint32_t now = millis();
  if (bat.simulated || (bat.sampled && now - bat.sampled < 3000)) return;
  bat.sampled = now | 1;
  int mv = boardBatteryMv(), before = bat.mv;
  bat.mv = mv;
  bool wasPlugged = batPlugged();
  bat.usb = boardUsbHost();
  // Without a battery the charger alone holds the pin near 4.5 V; a real cell stops at about 4.2 V.
  if (mv < 2600 || mv > 4350) {
    if (bat.lastPct >= 0) prefs.remove("batpct");  // what was remembered belongs to no battery
    bat.lastPct = -1;
    bat.charger = false;
    bat.pct = -1;
    bat.filt = 0;
    return;
  }
  // Plugging in lifts the voltage at once, unplugging drops it: much more than the screen's load does.
  if (before > 2600 && mv - before > 80) bat.charger = true;
  if (before > 2600 && before - mv > 80) bat.charger = false;
  if (wasPlugged != batPlugged()) bat.filt = 0;  // the old average belongs to the other situation
  bat.filt = bat.filt ? bat.filt * 0.9f + mv * 0.1f : mv;
  if (batPlugged()) {
    // Charging lifts the reading by about a tenth of a volt: take that off, and never count backwards.
    int estimate = batPercent((int)bat.filt - 100);
    bat.pct = max(bat.pct, max(bat.lastPct, estimate));
  } else {
    // At rest and under load the voltage moves: go down a point at a time, up only when clearly recovered.
    int measured = batPercent((int)bat.filt);
    if (bat.pct < 0 || bat.lastPct < 0 || measured > bat.pct + 4) bat.pct = measured;
    else if (measured < bat.pct && now - bat.dropAt >= 20000) {
      bat.pct--;
      bat.dropAt = now;
    }
  }
  batRemember();
}

static void batBegin() { bat.lastPct = prefs.getChar("batpct", -1); }

static String batLine() {
  if (bat.pct < 0) return bat.mv > 4350 ? "Not measured on USB" : "No battery";
  String v = String(bat.mv / 1000.0f, 2) + " V";
  if (!batPlugged()) return v + "  -  on battery";
  if (tall() && bat.pct < 100) return v + "  -  tap to calibrate";  // the line is shorter there
  return v + (bat.pct >= 100 ? "  -  plugged in, full" : "  -  plugged in. Tap to calibrate");
}
