// Claude Code companion for the Waveshare ESP32-S3-Touch-LCD-1.28: a round 240x240 touch screen. Every session is a
// little one circling the mascot; the one that needs you grows, glows and goes to the top.
//
// Touch: tap a little one for its session, hold the mascot for the summary, drag around the rim to step through the
// sessions, swipe left or right for the pages, The screensaver comes by itself, only while Claude is idle.
//
// Same serial protocol as firmware-waveshare (see its main.cpp), over the board's CH343 serial chip.
#include <Arduino.h>
#include <Preferences.h>
#include <lvgl.h>

#include "../../firmware/src/letter.h"
// The mascot: the T-Display's drawing at 112x112, run-length packed by assets/make_mascot.py.
extern const uint8_t mascotData[] asm("_binary_assets_mascot_bin_start");
#include "board.h"

static bool tall() { return false; }  // a circle is the same every way up
static float unit() { return 1.5f; }  // pixels per unit of the dongle's 160x80 picture

static Panel lcd;
static Preferences prefs;
static bool sdOk = false;  // no card slot

#include "ble.h"
#include "battery.h"
#include "garden.h"
#include "scenes.h"
#include "zen.h"

enum Page { PG_STATUS, PG_MONITOR, PG_STATS, PG_SAVER, PG_GARDEN, PG_MORE, PG_BLE, PAGE_COUNT };
static const char *PAGE_NAME[] = {"status", "monitor", "stats", "saver", "garden", "more", "bluetooth"};
static const int CYCLE[] = {PG_STATUS, PG_MONITOR, PG_STATS, PG_GARDEN, PG_MORE};  // what a swipe goes through
static const int CYCLE_LEN = 5;
static int page = PG_STATUS;
static uint8_t rotation = 0;

static const uint8_t SCREEN_LEVEL[] = {60, 130, 225};
static const int NIGHT_FROM = 22, NIGHT_UNTIL = 7;
static const uint32_t NAG_AFTER = 120000;
static uint8_t level = 2;
static uint32_t touchedAt = 0, needsSince = 0;

static String state = "sleep", title = "zzz", detail = "waiting for Claude";
static int sessions = 0;
static long cDone = 0, cTools = 0, cAllow = 0, cDeny = 0;
static uint32_t quietSince = 0, pcAt = 0, heardAt = 0;

static struct {
  int sPct = -1, wPct = -1, ctx = -1;
  long sSecs = -1;
  String week, model;
  uint32_t at = 0;
} usage;

static struct {
  bool active = false, allowable = false;
  String id;
  uint32_t start = 0, timeout = 20000;
} q;

static bool saverShowing = false, shooting = false, directDirty = true;
static void setPage(int next);
static void answer(const char *what);
static void tell(const String &line);
static void closeCard();
static bool quiet(const String &s) { return s == "idle" || s == "sleep"; }
static bool working(const String &s) { return !quiet(s) && s != "done" && s != "oops" && s != "ask"; }

// ---------------------------------------------------------------- colours and widgets

#define C_BG lv_color_hex(0x0E1116)
#define C_CARD lv_color_hex(0x1A2029)
#define C_TRACK lv_color_hex(0x262E3C)
#define C_TEXT lv_color_hex(0xF2F4F8)
#define C_MUTED lv_color_hex(0x98A2B3)
#define C_CLAY lv_color_hex(0xD97757)
#define C_GREEN lv_color_hex(0x5ADC78)
#define C_YELLOW lv_color_hex(0xFFD640)
#define C_RED lv_color_hex(0xFF8A8A)
#define C_BLUE lv_color_hex(0x5AAAFF)
#define C_EYE lv_color_hex(0x221612)

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t colour, int radius) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, colour, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  return o;
}

// lv_obj_set_style_* redraws even when nothing changes: these only touch what differs.
static void setColourIf(lv_obj_t *o, lv_style_prop_t prop, lv_color_t c, lv_style_selector_t sel = 0) {
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(o, prop, &v, sel) == LV_STYLE_RES_FOUND && v.color.full == c.full) return;
  v.color = c;
  lv_obj_set_local_style_prop(o, prop, v, sel);
}
static void setNumIf(lv_obj_t *o, lv_style_prop_t prop, int32_t n, lv_style_selector_t sel = 0) {
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(o, prop, &v, sel) == LV_STYLE_RES_FOUND && v.num == n) return;
  v.num = n;
  lv_obj_set_local_style_prop(o, prop, v, sel);
}

static lv_obj_t *circle(lv_obj_t *parent, int cx, int cy, int r, lv_color_t colour) {
  return box(parent, cx - r, cy - r, 2 * r, 2 * r, colour, LV_RADIUS_CIRCLE);
}
static void place(lv_obj_t *o, int cx, int cy, int r) {
  lv_obj_set_pos(o, cx - r, cy - r);
  lv_obj_set_size(o, 2 * r, 2 * r);
}

static lv_obj_t *ringBox(lv_obj_t *parent, int inset, int width, lv_color_t colour) {
  lv_obj_t *o = box(parent, inset, inset, W - 2 * inset, H - 2 * inset, C_BG, LV_RADIUS_CIRCLE);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(o, width, 0);
  lv_obj_set_style_border_color(o, colour, 0);
  return o;
}

// A line of text centred on the screen (or on cx), cut with dots when it is longer than `wide`.
static lv_obj_t *line(lv_obj_t *parent, int y, int wide, const lv_font_t *font, lv_color_t colour, const char *s = "", int cx = 120) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_pos(l, cx - wide / 2, y);
  lv_obj_set_size(l, wide, font->line_height);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, colour, 0);
  lv_label_set_text(l, s);
  return l;
}

static void put(lv_obj_t *label, const String &s) {
  // A dotted label holds its dots in its own text: compare with what was asked for instead.
  uint32_t want = 5381;
  for (size_t i = 0; i < s.length(); i++) want = want * 33 + (uint8_t)s[i];
  if ((uint32_t)(uintptr_t)lv_obj_get_user_data(label) == want) return;
  lv_obj_set_user_data(label, (void *)(uintptr_t)want);
  lv_label_set_text(label, s.c_str());
}

static void show(lv_obj_t *o, bool visible) {
  if (visible == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (visible) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t back, lv_color_t ink, const char *name,
                        lv_event_cb_t cb = NULL, lv_event_code_t code = LV_EVENT_CLICKED, void *data = NULL) {
  lv_obj_t *b = box(parent, x, y, w, h, back, h / 2);
  if (cb) {
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_PRESS_LOCK);  // sliding off cancels
    lv_obj_set_ext_click_area(b, 6);
    lv_obj_add_event_cb(b, cb, code, data);
  }
  lv_obj_t *l = lv_label_create(b);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(l, ink, 0);
  lv_label_set_text(l, name);
  lv_obj_center(l);
  return b;
}

static lv_obj_t *arcGauge(lv_obj_t *parent, int inset, int from, int to, int width, lv_color_t colour, bool clockwise) {
  lv_obj_t *a = lv_arc_create(parent);
  lv_obj_set_pos(a, inset, inset);
  lv_obj_set_size(a, W - 2 * inset, H - 2 * inset);
  lv_arc_set_bg_angles(a, from, to);
  lv_arc_set_mode(a, clockwise ? LV_ARC_MODE_NORMAL : LV_ARC_MODE_REVERSE);
  lv_arc_set_range(a, 0, 100);
  lv_arc_set_value(a, 0);
  lv_obj_remove_style(a, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_arc_color(a, colour, LV_PART_INDICATOR);
  return a;
}

static lv_color_t stateColour(const String &s) {
  if (s == "done") return C_GREEN;
  if (s == "oops") return C_RED;
  if (quiet(s)) return lv_color_hex(0x6B778C);
  if (s == "ask") return C_YELLOW;
  return C_BLUE;
}

// ---------------------------------------------------------------- sessions and agents

static const int MAX_ROWS = 8;
static struct Row {
  int depth;
  String state, name, what;
  long secs;
} rows[MAX_ROWS];
static int rowCount = 0;
static uint32_t rowsAt = 0;

static void setRows(const String *p, int n) {
  rowCount = 0;
  rowsAt = millis();
  for (int i = 1; i < n && rowCount < MAX_ROWS; i++) {
    String part[5];
    int start = 0, k = 0;
    for (; k < 4; k++) {
      int sep = p[i].indexOf('\x1f', start);
      if (sep < 0) break;
      part[k] = p[i].substring(start, sep);
      start = sep + 1;
    }
    if (k < 4) continue;
    part[4] = p[i].substring(start);
    Row &r = rows[rowCount++];
    r.depth = part[0] == "1";
    r.state = part[1];
    r.name = part[2];
    r.what = part[3];
    r.secs = part[4].toInt();
  }
}

// The rows that are sessions, in the computer's order (the most urgent first).
static int sessionRows(int *to) {
  int n = 0;
  for (int i = 0; i < rowCount; i++)
    if (!rows[i].depth) to[n++] = i;
  return n;
}

static String clockText(int row) {
  long s = rows[row].secs + (quiet(rows[row].state) || rows[row].state == "done" ? 0 : (millis() - rowsAt) / 1000);
  char t[16];
  snprintf(t, sizeof(t), "%ld:%02ld", s / 60, s % 60);
  return t;
}

// ---------------------------------------------------------------- the Claude page

static const int LITTLES = 6, DOTS = 8;
// Where the little ones circle: the top first, and never on the words below the mascot.
static const int SLOT[LITTLES] = {-90, 0, 180, -42, 222, 34};

static lv_obj_t *views[PAGE_COUNT];
static lv_obj_t *orbit, *critter, *stTitle, *stSub, *moreCount, *batLabel, *halo;
static struct {
  lv_obj_t *body, *eye[2];
  int x = 0, y = 0, r = 0;
  bool used = false;
  int row = 0;
} little[LITTLES];
static lv_obj_t *agentDot[DOTS];
static lv_color_t *critterBuf;
static int picked = -1;  // the little one under a rim drag

static void onRim(int angle, int radius, int &x, int &y) {
  x = 120 + lroundf(radius * cosf(angle * DEG_TO_RAD));
  y = 120 + lroundf(radius * sinf(angle * DEG_TO_RAD));
}

static void buildStatus(lv_obj_t *v) {
  critter = lv_canvas_create(v);
  lv_canvas_set_buffer(critter, critterBuf, 112, 112, LV_IMG_CF_TRUE_COLOR);
  lv_obj_set_pos(critter, 64, 42);
  lv_canvas_fill_bg(critter, C_BG, LV_OPA_COVER);
  orbit = ringBox(v, 23, 2, C_TRACK);  // over the mascot's corners, which would cut it
  stTitle = line(v, 156, 164, &lv_font_montserrat_20, C_BLUE);
  stSub = line(v, 180, 136, &lv_font_montserrat_12, C_MUTED);
  batLabel = line(v, 200, 80, &lv_font_montserrat_10, C_MUTED);
  halo = circle(v, 120, 24, 24, C_YELLOW);
  lv_obj_set_style_bg_opa(halo, LV_OPA_30, 0);
  for (int i = 0; i < DOTS; i++) agentDot[i] = circle(v, 0, 0, 5, C_BLUE);
  for (int i = 0; i < LITTLES; i++) {
    little[i].body = circle(v, 0, 0, 13, C_BLUE);
    lv_obj_set_style_border_width(little[i].body, 2, 0);
    lv_obj_set_style_border_color(little[i].body, C_BG, 0);
    for (int e = 0; e < 2; e++) little[i].eye[e] = box(v, 0, 0, 3, 7, C_EYE, 2);
  }
  moreCount = line(v, 0, 30, &lv_font_montserrat_12, C_TEXT);
  lv_obj_set_style_bg_color(moreCount, C_CARD, 0);
  lv_obj_set_style_bg_opa(moreCount, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(moreCount, 8, 0);
}

static void drawCritter(const String &as) {
  static const char *names[] = {"sleep", "idle", "think", "type", "read", "search", "run", "web", "agents", "ask", "done", "oops"};
  static const uint8_t durations[] = {30, 22, 18, 11, 20, 15, 9, 15, 15, 13, 10, 14};  // in 10 ms, 8 frames each
  int idx = 1;
  for (int i = 0; i < 12; i++)
    if (as == names[i]) idx = i;
  int key = idx * 8 + millis() / (durations[idx] * 10) % 8;
  static int lastKey = -1;
  if (lastKey == key) return;
  lastKey = key;
  uint32_t from, to;
  memcpy(&from, mascotData + 4 * key, 4);
  memcpy(&to, mascotData + 4 * (key + 1), 4);
  int at = 0;
  for (uint32_t r = from; r < to; r += 3) {  // runs of: count, RGB565 big-endian
    lv_color_t colour;
    colour.full = mascotData[r + 1] | mascotData[r + 2] << 8;  // LV_COLOR_16_SWAP
    for (int n = mascotData[r]; n && at < 112 * 112; n--) critterBuf[at++] = colour;
  }
  lv_obj_invalidate(critter);
}

static void placeLittles(const int *list, int n) {
  // The little ones, their agents beside them.
  int shown = min(n, LITTLES), dots = 0;
  for (int i = 0; i < LITTLES; i++) {
    bool used = i < shown;
    little[i].used = used;
    show(little[i].body, used);
    for (int e = 0; e < 2; e++) show(little[i].eye[e], used);
    if (!used) continue;
    Row &r = rows[list[i]];
    little[i].row = list[i];
    int rad = i == picked ? 17 : r.state == "ask" ? 17 : r.state == "done" ? 15 : 13, x, y;
    onRim(SLOT[i], 96, x, y);
    if (little[i].x != x || little[i].y != y || little[i].r != rad) {
      little[i].x = x, little[i].y = y, little[i].r = rad;
      place(little[i].body, x, y, rad);
      for (int e = 0; e < 2; e++) lv_obj_set_pos(little[i].eye[e], x - 5 + e * 8, y - 4);
    }
    setColourIf(little[i].body, LV_STYLE_BG_COLOR, stateColour(r.state));
    setColourIf(little[i].body, LV_STYLE_BORDER_COLOR, i == picked ? C_TEXT : C_BG);
    int k = 0;
    for (int a = list[i] + 1; a < rowCount && rows[a].depth && k < 2 && dots < DOTS; a++, k++, dots++) {
      int ax, ay;
      onRim(SLOT[i] + (k ? -19 : 19), 101, ax, ay);
      lv_obj_set_pos(agentDot[dots], ax - 5, ay - 5);
      setColourIf(agentDot[dots], LV_STYLE_BG_COLOR, stateColour(rows[a].state));
      show(agentDot[dots], true);
    }
  }
  for (int i = dots; i < DOTS; i++) show(agentDot[i], false);
  show(moreCount, n > LITTLES);
  if (n > LITTLES) {
    put(moreCount, "+" + String(n - LITTLES));
    lv_obj_set_pos(moreCount, 45, 192);
  }
}

static void updateOrbit(int needy, uint32_t now) {
  // The one that needs you glows, and the ring turns yellow with it.
  bool asking = heardAt && (needy >= 0 || state == "ask");
  show(halo, needy >= 0 && needy < LITTLES);
  if (needy >= 0 && needy < LITTLES) {
    int x, y;
    onRim(SLOT[needy], 96, x, y);
    place(halo, x, y, 22 + (now / 400 % 2) * 3);
  }
  setColourIf(orbit, LV_STYLE_BORDER_COLOR, !heardAt ? lv_color_hex(0x5A282C) : asking ? lv_color_hex(now / 500 % 2 ? 0xFFD640 : 0x786428) : state == "done" ? lv_color_hex(0x28643C) : C_TRACK);
  setNumIf(orbit, LV_STYLE_BORDER_WIDTH, asking ? 4 : 2);
}

// The headline and the line under it, their colour, and the pose the mascot takes with them.
static void statusWords(const int *list, int n, int busy, int agents, int needy, String &head, String &sub, String &as,
                        lv_color_t &ink) {
  int shown = min(n, LITTLES);
  if (picked >= 0 && picked < shown) {
    Row &r = rows[list[picked]];
    head = r.name;
    sub = r.what;
    ink = stateColour(r.state);
  } else if (!heardAt) {
    head = "No computer";
    sub = "looking...";
    ink = C_RED;
    as = "sleep";
  } else if (needy >= 0) {
    head = rows[list[needy]].name;
    sub = "needs you - tap it";
    ink = C_YELLOW;
    as = "ask";
  } else if (busy >= 2) {
    head = String(busy) + " working";
    sub = agents ? String(agents) + (agents == 1 ? " agent helping" : " agents helping") : rows[list[0]].name;
    ink = C_BLUE;
  } else {
    head = state == "sleep" ? String("Asleep") : title;
    String d = detail;
    d.replace('\x1f', ' ');
    sub = state == "sleep" ? String("no session") : n == 1 && working(rows[list[0]].state) ? rows[list[0]].name + "  " + clockText(list[0]) : d;
  }
}

static void updateBatteryLabel() {
  bool bats = bat.pct >= 0;
  show(batLabel, bats);
  if (bats) {
    put(batLabel, String(LV_SYMBOL_CHARGE) + " " + String(bat.pct) + "%");
    setColourIf(batLabel, LV_STYLE_TEXT_COLOR, batPlugged() ? C_YELLOW : bat.pct < 20 ? C_RED : C_MUTED);
  }
}

static void updateStatus() {
  uint32_t now = millis();
  int list[MAX_ROWS], n = heardAt ? sessionRows(list) : 0;
  int busy = 0, agents = 0, needy = -1;
  for (int i = 0; i < n; i++) {
    if (working(rows[list[i]].state)) busy++;
    if (needy < 0 && rows[list[i]].state == "ask") needy = i;
  }
  for (int i = 0; i < rowCount; i++)
    if (rows[i].depth && working(rows[i].state)) agents++;

  placeLittles(list, n);
  updateOrbit(needy, now);

  // The words.
  String head, sub, as = state;
  lv_color_t ink = stateColour(state);
  statusWords(list, n, busy, agents, needy, head, sub, as, ink);
  put(stTitle, head);
  put(stSub, sub);
  setColourIf(stTitle, LV_STYLE_TEXT_COLOR, ink);

  drawCritter(as);
  updateBatteryLabel();
}

// ---------------------------------------------------------------- the PC and usage pages

static lv_obj_t *monBody, *arcRam, *arcDisk, *ramValue, *diskValue, *cpuLabel, *gpuLabel;
static lv_obj_t *arcS, *arcW, *sPct, *sReset, *wPct, *wReset, *ctxLabel;

static void buildMonitor(lv_obj_t *v) {
  line(v, 112, 200, &lv_font_montserrat_14, C_MUTED, "No data from the computer");
  monBody = box(v, 0, 0, W, H, C_BG, 0);
  arcRam = arcGauge(monBody, 6, 110, 250, 12, C_GREEN, true);
  arcDisk = arcGauge(monBody, 6, 290, 70, 12, C_BLUE, false);
  line(monBody, 36, 100, &lv_font_montserrat_12, C_GREEN, "Memory", 82);
  line(monBody, 36, 100, &lv_font_montserrat_12, C_BLUE, "Disk", 158);
  ramValue = line(monBody, 66, 90, &lv_font_montserrat_24, C_TEXT, "--", 78);
  diskValue = line(monBody, 66, 90, &lv_font_montserrat_24, C_TEXT, "--", 162);
  line(monBody, 94, 80, &lv_font_montserrat_10, C_MUTED, "GB free", 78);
  line(monBody, 94, 80, &lv_font_montserrat_10, C_MUTED, "GB free", 162);
  cpuLabel = line(monBody, 134, 160, &lv_font_montserrat_20, C_CLAY, "CPU --");
  gpuLabel = line(monBody, 166, 160, &lv_font_montserrat_20, lv_color_hex(0xB794F6), "GPU --");
}

static void buildStats(lv_obj_t *v) {
  arcS = arcGauge(v, 4, 135, 45, 11, C_CLAY, true);
  arcW = arcGauge(v, 20, 135, 45, 11, C_BLUE, true);
  line(v, 52, 120, &lv_font_montserrat_12, C_CLAY, "Session");
  sPct = line(v, 68, 130, &lv_font_montserrat_24, C_TEXT, "--");
  sReset = line(v, 98, 150, &lv_font_montserrat_12, C_MUTED, "Waiting for Claude Code");
  wPct = line(v, 124, 150, &lv_font_montserrat_16, C_BLUE, "Week --");
  wReset = line(v, 146, 150, &lv_font_montserrat_12, C_MUTED);
  ctxLabel = line(v, 196, 110, &lv_font_montserrat_10, C_MUTED);
}

static String duration(long secs) {
  long m = (secs + 59) / 60;
  if (m >= 60) return String(m / 60) + " h " + String(m % 60) + " min";
  return String(m) + " min";
}

static void updateStats() {
  long since = usage.at ? (millis() - usage.at) / 1000 : 0;
  long left = usage.sSecs >= 0 ? usage.sSecs - since : -1;
  int s = usage.sSecs >= 0 && left <= 0 ? -1 : usage.sPct;
  lv_arc_set_value(arcS, max(0, s));
  lv_arc_set_value(arcW, max(0, usage.wPct));
  put(sPct, s < 0 ? String("--") : String(s) + "%");
  put(sReset, s < 0 || left <= 0 ? String("Waiting for Claude Code") : "Resets in " + duration(left));
  put(wPct, usage.wPct < 0 ? String("Week --") : "Week " + String(usage.wPct) + "%");
  put(wReset, usage.wPct < 0 ? String("") : "Resets " + usage.week);
  put(ctxLabel, usage.ctx < 0 ? String("") : "Context used " + String(usage.ctx) + "%");
}

static String gigabytes(long mb) {
  float gb = mb / 1024.0f;
  return String(gb, gb < 100 ? 1 : 0);
}

static void updateMonitor(long ramFree, long ramTotal, long diskFree, long diskTotal, int cpu, int gpu) {
  put(ramValue, gigabytes(ramFree));
  put(diskValue, gigabytes(diskFree));
  lv_arc_set_value(arcRam, ramTotal ? 100 - (int)(100LL * ramFree / ramTotal) : 0);
  lv_arc_set_value(arcDisk, diskTotal ? 100 - (int)(100LL * diskFree / diskTotal) : 0);
  put(cpuLabel, "CPU " + String(cpu) + "%");
  put(gpuLabel, gpu >= 0 ? "GPU " + String(gpu) + "%" : String("GPU --"));
}

// ---------------------------------------------------------------- settings

enum Setting { S_SAVER, S_BLE, S_BRIGHT, S_TURN, S_FACE, S_ECO, S_BATTERY, S_OFF, SETTINGS };
static const char *SETTING_NAME[] = {"Screensaver", "Bluetooth", "Brightness", "Turn screen", "Face down sleeps", "Eco mode", "Battery", "Power off"};
static lv_obj_t *moreList, *setValue[SETTINGS];
static bool batSaver = false, faceSleep = true, ecoSleep = false;
static uint32_t ECO_AFTER = 60000, offArmedAt = 0, lowAt = 0, lowShownAt = 0;

static void powerOff() {
  lcd.setBrightness(0);
  lcd.sleep();
  NimBLEDevice::deinit(true);
  boardPowerDown();
}

static void turnScreen(uint8_t next) {
  rotation = next & 3;
  prefs.putUChar("rot", rotation);
  lcd.setRotation(rotation);
  lv_obj_invalidate(lv_scr_act());
  directDirty = true;
}

static void updateMore() {
  static const char *levels[] = {"Low", "Mid", "High"};
  put(setValue[S_SAVER], "");
  put(setValue[S_BLE], bleSecure ? String("Connected") : "Paired computers: " + String(NimBLEDevice::getNumBonds()));
  put(setValue[S_BRIGHT], levels[level]);
  put(setValue[S_TURN], String(rotation * 90) + "\xC2\xB0");
  put(setValue[S_FACE], faceSleep ? "On" : "Off");
  put(setValue[S_ECO], batSaver ? "On battery: screen off when idle" : "Off");
  put(setValue[S_BATTERY], bat.pct < 0 ? String("No battery") : String(bat.pct) + "%  " + batLine());
  put(setValue[S_OFF], offArmedAt && millis() - offArmedAt < 4000 ? "Tap again to switch off" : "");
}

static void onSetting(lv_event_t *e) {
  switch ((int)(intptr_t)lv_event_get_user_data(e)) {
    case S_SAVER: setPage(PG_SAVER); return;
    case S_BLE: setPage(PG_BLE); return;
    case S_BRIGHT:
      level = (level + 1) % 3;
      prefs.putUChar("level", level);
      break;
    case S_TURN: turnScreen(rotation + 1); break;
    case S_FACE:
      faceSleep = !faceSleep;
      prefs.putBool("face", faceSleep);
      break;
    case S_ECO:
      batSaver = !batSaver;
      prefs.putBool("batsave", batSaver);
      break;
    case S_BATTERY:
      if (batPlugged() && bat.pct >= 0) batFull();
      break;
    case S_OFF:
      if (offArmedAt && millis() - offArmedAt < 4000) powerOff();
      offArmedAt = millis() | 1;
      break;
  }
  updateMore();
}

static void buildMore(lv_obj_t *v) {
  moreList = box(v, 0, 0, W, H, C_BG, 0);
  lv_obj_add_flag(moreList, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(moreList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(moreList, LV_SCROLLBAR_MODE_OFF);
  line(moreList, 24, 120, &lv_font_montserrat_16, C_CLAY, "Settings");
  for (int i = 0; i < SETTINGS; i++) {
    lv_obj_t *c = box(moreList, 30, 52 + i * 56, 180, 50, C_CARD, 25);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, onSetting, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    line(c, i == S_SAVER ? 17 : 8, 170, &lv_font_montserrat_14, C_TEXT, SETTING_NAME[i], 90);
    setValue[i] = line(c, 27, 164, &lv_font_montserrat_10, C_MUTED, "", 90);
  }
  box(moreList, 0, 52 + SETTINGS * 56 + 50, 1, 8, C_BG, 0);  // room to bring the last row to the middle
}

static lv_obj_t *bleState, *bleCount, *bleHelp, *blePasskey, *bleForgetFill;
static uint32_t forgetHeld = 0;

static void onPair(lv_event_t *) {
  pairingUntil = millis() + PAIRING_TIME;
  bleChanged = true;
}
static void onForget(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) {
    forgetHeld = millis();
  } else if (code == LV_EVENT_PRESSING && forgetHeld) {
    uint32_t held = millis() - forgetHeld;
    lv_obj_set_width(bleForgetFill, min<uint32_t>(120, held * 120 / 1500));
    if (held >= 1500) {
      forgetHeld = 0;
      lv_obj_set_width(bleForgetFill, 0);
      bleForget();
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    forgetHeld = 0;
    lv_obj_set_width(bleForgetFill, 0);
  }
}
static void onBleBack(lv_event_t *) { setPage(PG_MORE); }

static void buildBle(lv_obj_t *v) {
  line(v, 20, 140, &lv_font_montserrat_14, C_CLAY, bleName);
  bleState = line(v, 44, 180, &lv_font_montserrat_16, C_TEXT);
  bleCount = line(v, 66, 190, &lv_font_montserrat_12, C_MUTED);
  blePasskey = line(v, 90, 190, &lv_font_montserrat_24, C_YELLOW);
  bleHelp = line(v, 83, 200, &lv_font_montserrat_12, C_MUTED);
  lv_obj_set_height(bleHelp, 46);
  lv_label_set_long_mode(bleHelp, LV_LABEL_LONG_WRAP);
  button(v, 60, 130, 120, 34, C_CLAY, C_BG, "Start Pairing", onPair);
  lv_obj_t *f = button(v, 60, 168, 120, 32, lv_color_hex(0x3A1F25), C_RED, "Hold to forget", onForget, LV_EVENT_ALL);
  lv_obj_set_style_clip_corner(f, true, 0);
  bleForgetFill = box(f, 0, 0, 0, 32, lv_color_hex(0x6A2A36), 0);
  lv_obj_move_background(bleForgetFill);
  button(v, 90, 205, 60, 24, C_CARD, C_TEXT, "Back", onBleBack);
}

static void updateBle() {
  put(bleState, bleSecure ? "Connected" : passkey ? "Pairing code" : pairingOpen() ? "Ready to pair" : "Not connected");
  put(bleCount, "Paired computers: " + String(NimBLEDevice::getNumBonds()));
  char code[16] = "";
  if (passkey) snprintf(code, sizeof(code), "%03lu %03lu", (unsigned long)(passkey / 1000), (unsigned long)(passkey % 1000));
  put(blePasskey, code);
  put(bleHelp, passkey ? String("") : pairingOpen() ? "On the computer: Bluetooth settings, Add device, " + String(bleName) + ". " +
                                              String((pairingUntil - millis()) / 1000) + " s left." : String("Start pairing to connect."));
}

// ---------------------------------------------------------------- cards over the pages

enum CardKind { NONE, DETAIL, SUMMARY };
static lv_obj_t *cardBox = NULL, *cardTime = NULL, *stopFill = NULL, *stopLabel = NULL;
static CardKind cardKind = NONE;
static String cardName;  // the session a detail card is about
static uint32_t brakeHeld = 0;
static bool brakePulled = false;

static void closeCard() {
  if (!cardBox) return;
  lv_obj_del_async(cardBox);
  cardBox = cardTime = stopFill = stopLabel = NULL;
  cardKind = NONE;
  brakeHeld = 0;
  directDirty = true;
}
static void onClose(lv_event_t *) { closeCard(); }

// The brake: hold, and the computer stops Claude at its next step.
static void onBrake(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (brakePulled || !stopFill) return;
  if (code == LV_EVENT_PRESSED) {
    brakeHeld = millis();
  } else if (code == LV_EVENT_PRESSING && brakeHeld) {
    uint32_t held = millis() - brakeHeld;
    lv_obj_set_width(stopFill, min<uint32_t>(106, held * 106 / 800));
    if (held >= 800) {
      brakeHeld = 0;
      brakePulled = true;
      lv_label_set_text(stopLabel, "Stopping...");
      tell("B");
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    brakeHeld = 0;
    lv_obj_set_width(stopFill, 0);
  }
}

static lv_obj_t *openCard(CardKind kind, lv_color_t edge) {
  closeCard();
  cardKind = kind;
  cardBox = box(lv_scr_act(), 0, 0, W, H, C_BG, 0);
  lv_obj_add_flag(cardBox, LV_OBJ_FLAG_CLICKABLE);
  ringBox(cardBox, 2, 4, edge);
  directDirty = true;
  quietSince = millis();
  return cardBox;
}

static void cardButtons(lv_obj_t *c, bool stoppable) {  // kept clear of the round edge
  if (stoppable) {
    button(c, 38, 166, 56, 32, C_CARD, C_TEXT, "Back", onClose);
    lv_obj_t *s = button(c, 100, 166, 106, 32, lv_color_hex(0x3A1F25), C_RED, "Hold to stop", onBrake, LV_EVENT_ALL);
    lv_obj_set_style_clip_corner(s, true, 0);
    stopFill = box(s, 0, 0, 0, 32, lv_color_hex(0x6A2A36), 0);
    lv_obj_move_background(stopFill);
    stopLabel = lv_obj_get_child(s, 1);
  } else {
    button(c, 82, 184, 76, 32, C_CARD, C_TEXT, "Back", onClose);
  }
  brakePulled = false;
}

static void nameBrake(int running) {  // it stops them all, and says so
  if (stopLabel && running > 1) {
    lv_label_set_text(stopLabel, "Hold: stop all");
    lv_obj_center(stopLabel);
  }
}

static void openDetail(int row) {
  Row &r = rows[row];
  lv_obj_t *c = openCard(DETAIL, stateColour(r.state));
  cardName = r.name;
  circle(c, 120, 26, 14, stateColour(r.state));
  box(c, 115, 22, 3, 7, C_EYE, 2);
  box(c, 123, 22, 3, 7, C_EYE, 2);
  line(c, 46, 170, &lv_font_montserrat_20, C_TEXT, r.name.c_str());
  lv_obj_t *what = line(c, 76, 184, &lv_font_montserrat_14, C_TEXT, "");
  lv_obj_set_height(what, 34);
  lv_label_set_text(what, r.what.c_str());
  cardTime = line(c, 114, 180, &lv_font_montserrat_12, C_MUTED);
  int y = 134, k = 0;
  for (int a = row + 1; a < rowCount && rows[a].depth; a++, k++) {
    if (k < 2) line(c, y + k * 16, 180, &lv_font_montserrat_12, stateColour(rows[a].state), (rows[a].name + ": " + rows[a].what).c_str());
  }
  cardButtons(c, working(r.state));
  int list[MAX_ROWS], n = sessionRows(list), busy = 0;
  for (int i = 0; i < n; i++)
    if (working(rows[list[i]].state)) busy++;
  nameBrake(busy);
}

static void openSummary() {
  lv_obj_t *c = openCard(SUMMARY, C_CLAY);
  int list[MAX_ROWS], n = sessionRows(list), busy = 0;
  for (int i = 0; i < n; i++)
    if (working(rows[list[i]].state)) busy++;
  line(c, 28, 150, &lv_font_montserrat_16, C_CLAY, "Today");
  line(c, 56, 180, &lv_font_montserrat_20, C_TEXT, (cDone == 1 ? String("1 task finished") : cDone ? String(cDone) + " tasks finished" : String("No task finished")).c_str());
  line(c, 86, 190, &lv_font_montserrat_14, C_TEXT, (String(n) + (n == 1 ? " session, " : " sessions, ") + String(busy) + " working").c_str());
  line(c, 116, 190, &lv_font_montserrat_14, C_CLAY, usage.sPct < 0 ? "Session --" : ("Session " + String(usage.sPct) + "%").c_str());
  line(c, 138, 190, &lv_font_montserrat_14, C_BLUE, usage.wPct < 0 ? "Week --" : ("Week " + String(usage.wPct) + "%").c_str());
  cardButtons(c, busy > 0);
  nameBrake(busy);
}

static void updateCard() {
  if (cardKind != DETAIL || !cardTime) return;
  for (int i = 0; i < rowCount; i++)
    if (!rows[i].depth && rows[i].name == cardName) {
      put(cardTime, String(rows[i].state == "ask" ? "waiting for " : working(rows[i].state) ? "working for " : "") + clockText(i));
      return;
    }
  closeCard();  // that session has ended
}

// ---------------------------------------------------------------- the permission card

static lv_obj_t *ask, *askCount, *askTool, *askBox, *askText, *askHint, *allowBtn, *allowFill, *allowLabel;
static lv_obj_t *flashBox, *flashLabel;
static uint32_t flashUntil = 0, allowHeld = 0;

static void onDeny(lv_event_t *) {
  if (q.active) answer("deny");
}
static void onToPc(lv_event_t *) {
  if (q.active) answer("pc");
}
static void onAllow(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (!q.active || !q.allowable) return;
  if (code == LV_EVENT_PRESSED) {
    allowHeld = millis();
  } else if (code == LV_EVENT_PRESSING && allowHeld) {
    uint32_t held = millis() - allowHeld;
    lv_obj_set_width(allowFill, min<uint32_t>(116, held * 116 / 1200));
    if (held >= 1200) answer("allow");
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    allowHeld = 0;
    lv_obj_set_width(allowFill, 0);
  }
}

static void buildQuestion(lv_obj_t *scr) {
  ask = box(scr, 0, 0, W, H, C_BG, 0);
  lv_obj_add_flag(ask, LV_OBJ_FLAG_CLICKABLE);
  askCount = arcGauge(ask, 1, 270, 269, 6, C_YELLOW, true);
  askTool = line(ask, 28, 150, &lv_font_montserrat_20, C_YELLOW);
  askBox = box(ask, 26, 58, 188, 84, C_CARD, 12);
  askText = lv_label_create(askBox);
  lv_obj_set_pos(askText, 8, 6);
  lv_obj_set_width(askText, 172);
  lv_label_set_long_mode(askText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(askText, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(askText, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(askText, C_TEXT, 0);
  button(ask, 28, 150, 62, 44, lv_color_hex(0x3A1F25), C_RED, "Deny", onDeny);
  allowBtn = button(ask, 96, 150, 116, 44, lv_color_hex(0x163524), C_GREEN, "Hold to allow", onAllow, LV_EVENT_ALL);
  lv_obj_set_style_clip_corner(allowBtn, true, 0);
  allowFill = box(allowBtn, 0, 0, 0, 44, lv_color_hex(0x24663E), 0);
  lv_obj_move_background(allowFill);
  allowLabel = lv_obj_get_child(allowBtn, 1);
  lv_obj_t *pc = button(ask, 60, 197, 120, 28, C_BG, C_MUTED, "", onToPc);
  askHint = lv_obj_get_child(pc, 0);
  lv_obj_set_style_text_font(askHint, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_align(askHint, LV_TEXT_ALIGN_CENTER, 0);
  show(ask, false);
}

static void answer(const char *what) {
  Serial.printf("D\t%s\t%s\n", q.id.c_str(), what);
  if (bleSecure && bleHasKey) bleSend("D\t" + q.id + "\t" + what + "\t" + sign("D|" + q.id + "|" + what));
  q.active = false;
  allowHeld = 0;
  directDirty = true;
  show(ask, false);
  bool allow = !strcmp(what, "allow"), deny = !strcmp(what, "deny");
  lv_obj_set_style_bg_color(flashBox, allow ? C_GREEN : deny ? C_RED : C_BLUE, 0);
  lv_label_set_text(flashLabel, allow ? "ALLOWED" : deny ? "DENIED" : "ON THE COMPUTER");
  lv_obj_center(flashLabel);
  show(flashBox, true);
  flashUntil = millis() + 900;
}

static bool blockTouch = false;  // ignore the finger until it has been lifted

static void askQuestion(const String &id, const String &tool, String what, bool allowable, int seconds) {
  q.active = true;
  q.id = id;
  q.start = millis();
  q.timeout = seconds * 1000UL;
  allowHeld = 0;
  blockTouch = true;
  closeCard();
  what.replace('\x1f', '\n');
  show(flashBox, false);
  flashUntil = 0;
  show(ask, true);
  lv_label_set_text(askText, what.c_str());
  put(askTool, tool);
  lv_obj_update_layout(ask);
  // Never offer to approve something that is not entirely on screen.
  q.allowable = allowable && lv_obj_get_height(askText) <= lv_obj_get_height(askBox) - 10;
  lv_label_set_text(askHint, q.allowable ? "Tap here to answer\non the computer" : "Too long: tap here,\nanswer on the computer");
  lv_obj_center(askHint);
  lv_obj_set_width(allowFill, 0);
  lv_obj_set_style_bg_color(allowBtn, q.allowable ? lv_color_hex(0x163524) : C_CARD, 0);
  lv_obj_set_style_text_color(allowLabel, q.allowable ? C_GREEN : C_MUTED, 0);
  lv_label_set_text(allowLabel, q.allowable ? "Hold to allow" : "On the computer");
  lv_obj_center(allowLabel);
}

// ---------------------------------------------------------------- the jar, the recap, the low battery

static const int MAX_NOTES = 12;
static struct {
  String label, text;
} notes[MAX_NOTES];
static uint32_t jarHave = 0, jarNewest = 0, jarSeen = 0;
static bool reading = false;
static int noteAt = 0;
static lv_obj_t *jarView, *noteLabel, *noteText;

static void showNote() {
  noteAt = constrain(noteAt, 0, max(0, jarCount - 1));
  put(noteLabel, notes[noteAt].label + "  " + String(noteAt + 1) + " of " + String(jarCount));
  lv_label_set_text(noteText, notes[noteAt].text.c_str());
}
static void markJar() { jarNew = jarCount && jarNewest > jarSeen; }
static void openJar(bool open) {
  reading = open && jarCount;
  directDirty = true;
  show(jarView, reading);
  if (!reading) return;
  noteAt = 0;
  showNote();
  jarSeen = jarNewest;
  prefs.putUInt("jar", jarSeen);
  markJar();
}
static void onJarBack(lv_event_t *) { openJar(false); }
static void onNote(lv_event_t *e) {
  noteAt += (int)(intptr_t)lv_event_get_user_data(e);
  showNote();
}
static void buildJar(lv_obj_t *scr) {
  jarView = box(scr, 0, 0, W, H, C_BG, 0);
  line(jarView, 18, 130, &lv_font_montserrat_14, C_CLAY, "From Claude");
  noteLabel = line(jarView, 39, 180, &lv_font_montserrat_10, C_MUTED);
  lv_obj_t *c = box(jarView, 26, 55, 188, 122, C_CARD, 14);
  noteText = lv_label_create(c);
  lv_obj_set_pos(noteText, 8, 8);
  lv_obj_set_width(noteText, 172);
  lv_label_set_long_mode(noteText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(noteText, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(noteText, C_TEXT, 0);
  button(jarView, 46, 182, 70, 26, C_CARD, C_TEXT, "Newer", onNote, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
  button(jarView, 124, 182, 70, 26, C_CARD, C_TEXT, "Older", onNote, LV_EVENT_CLICKED, (void *)(intptr_t)1);
  button(jarView, 88, 212, 64, 22, C_CARD, C_TEXT, "Back", onJarBack);
  show(jarView, false);
}

static struct {
  uint32_t number = 0, seen = 0;
  int minutes = 0, tasks = 0;
  String waiting;
} recap;
static lv_obj_t *recapBox = NULL, *lowBox = NULL;
static bool recapDue() { return !recapBox && recap.number && recap.number != recap.seen; }
static bool covered() { return q.active || flashUntil || recapBox || lowBox || cardBox; }

static void closeRecap() {
  if (!recapBox) return;
  lv_obj_del_async(recapBox);
  recapBox = NULL;
  directDirty = true;
}
static void openRecap() {
  recap.seen = recap.number;
  tell("W!");
  recapBox = box(lv_scr_act(), 0, 0, W, H, C_BG, 0);
  lv_obj_move_to_index(recapBox, lv_obj_get_index(ask));
  line(recapBox, 46, 160, &lv_font_montserrat_16, C_CLAY, "While you were away");
  line(recapBox, 72, 160, &lv_font_montserrat_12, C_MUTED, duration(recap.minutes * 60L).c_str());
  line(recapBox, 106, 190, &lv_font_montserrat_20, C_TEXT,
       (recap.tasks == 1 ? String("1 task finished") : recap.tasks ? String(recap.tasks) + " tasks finished" : String("No task finished")).c_str());
  line(recapBox, 140, 200, &lv_font_montserrat_14, recap.waiting.length() ? C_YELLOW : C_GREEN,
       (recap.waiting.length() ? "Needs you: " + recap.waiting : String("Nothing is waiting for you")).c_str());
  line(recapBox, 190, 100, &lv_font_montserrat_12, C_MUTED, "Tap to close");
  directDirty = true;
}

static void closeLow() {
  if (!lowBox) return;
  lv_obj_del_async(lowBox);
  lowBox = NULL;
  directDirty = true;
}
static void checkLow(uint32_t now) {
  bool low = bat.pct >= 0 && bat.pct <= 10 && !batPlugged();
  if (lowBox && (!low || now - lowShownAt > 8000)) closeLow();
  else if (!lowBox && low && !q.active && !passkey && (!lowAt || now - lowAt > 120000)) {
    lowAt = lowShownAt = now;
    lowBox = box(lv_scr_act(), 0, 0, W, H, C_BG, 0);
    lv_obj_move_to_index(lowBox, lv_obj_get_index(ask));
    ringBox(lowBox, 2, 6, C_RED);
    line(lowBox, 56, 60, &lv_font_montserrat_24, C_RED, LV_SYMBOL_CHARGE);
    line(lowBox, 104, 190, &lv_font_montserrat_24, C_RED, "Low battery");
    line(lowBox, 146, 160, &lv_font_montserrat_16, C_TEXT, "Please charge");
    directDirty = true;
  }
}

static void handlePower() {
  uint32_t now = millis();
  batSample();
  static uint32_t last = 0;
  if (now - last >= 500) {
    last = now;
    checkLow(now);
    if (page == PG_MORE) updateMore();
  }
  bool want = batSaver && !batPlugged() && bat.pct >= 0 && !q.active && !passkey && !lowBox && quiet(state) &&
              now - quietSince > ECO_AFTER;
  if (want != ecoSleep) {
    ecoSleep = want;
    setCpuFrequencyMhz(want ? 80 : 240);
    directDirty = true;
    lv_obj_invalidate(lv_scr_act());
  }
}

// ---------------------------------------------------------------- motion: face down sleeps, picking up wakes

static bool faceDown = false;
static int faceSign = 1;  // the sign of the sensor's Z when the screen looks up
static void handleMotion() {
  static uint32_t last = 0, downSince = 0;
  static int px = 0, py = 0, pz = 0;
  uint32_t now = millis();
  if (now - last < 150) return;
  last = now;
  int x, y, z;
  if (!boardTilt(x, y, z)) return;
  if (abs(x - px) + abs(y - py) + abs(z - pz) > 250) {  // moved: picked up, so wake
    quietSince = now;
    touchedAt = now;
  }
  px = x, py = y, pz = z;
  bool down = faceSleep && z * faceSign < -750;
  if (!down) downSince = 0;
  else if (!downSince) downSince = now | 1;
  faceDown = downSince && now - downSince > 1200;
}

// ---------------------------------------------------------------- pages

static void buildUi() {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C_BG, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < PAGE_COUNT; i++) {
    views[i] = box(scr, 0, 0, W, H, C_BG, 0);
    show(views[i], i == PG_STATUS);
  }
  buildStatus(views[PG_STATUS]);
  buildMonitor(views[PG_MONITOR]);
  buildStats(views[PG_STATS]);
  buildMore(views[PG_MORE]);
  buildBle(views[PG_BLE]);
  buildJar(scr);
  buildQuestion(scr);
  flashBox = box(scr, 0, 0, W, H, C_GREEN, 0);
  flashLabel = lv_label_create(flashBox);
  lv_obj_set_style_text_font(flashLabel, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(flashLabel, C_BG, 0);
  show(flashBox, false);
}

static const int ZEN = SCENE_COUNT, SAVER_ITEMS = SCENE_COUNT + 1;
static int saverChoice = -1;
static int sceneNow = 0;
static uint32_t sceneStart = 0, saverDrawn = 0;

static void showScene(int next) {
  sceneNow = next;
  sceneStart = millis();
  directDirty = true;
}

static void stopReplay();

static void setPage(int next) {
  if (page == PG_BLE && next != PG_BLE) pairingUntil = 0;
  page = next;
  saverShowing = false;
  quietSince = millis();
  directDirty = true;
  reading = false;
  picked = -1;
  closeCard();
  stopReplay();
  show(jarView, false);
  if (page == PG_SAVER) showScene(saverChoice >= 0 ? saverChoice : 0);
  if (page == PG_MORE) {
    lv_obj_scroll_to_y(moreList, 0, LV_ANIM_OFF);
    updateMore();
  }
  for (int i = 0; i < PAGE_COUNT; i++) show(views[i], i == page);
  bleChanged = true;
  tell(String("V\t") + PAGE_NAME[page]);
}

static void stepPage(int by) {
  int at = 0;
  for (int i = 0; i < CYCLE_LEN; i++)
    if (CYCLE[i] == page) at = i;
  setPage(CYCLE[(at + by + CYCLE_LEN) % CYCLE_LEN]);
}

// ---------------------------------------------------------------- drawing outside LVGL

static void dumpRect(int x, int y, int w, int h, const uint16_t *swapped) {
  Serial.printf("R %d %d %d %d\n", x, y, w, h);
  for (int j = 0; j < h; j++) {
    const uint16_t *row = swapped + j * w;
    for (int i = 0; i < w;) {
      int n = 1;
      while (i + n < w && row[i + n] == row[i]) n++;
      Serial.printf("%x:%x,", n, __builtin_bswap16(row[i]));
      i += n;
    }
    Serial.println();
  }
}

static const int BAND = 48;
static LGFX_Sprite band(&lcd);

static void pushBand(int top) {
  if (shooting) dumpRect(0, top, W, min(BAND, H - top), (const uint16_t *)band.getBuffer());
  else band.pushSprite(0, top);
}

static void paintGarden(const Garden &g, uint32_t date, int hour, uint32_t hold) {
  uint32_t now = millis();
  for (int top = 0; top < VIEW_H; top += BAND) {
    drawGarden(band, top, g, date, hour, hold, now);
    pushBand(top);
  }
}

static uint32_t replayAt = 0;
static const Garden *replayOf = &garden;
static uint32_t gardenHold = 0;

static void stopReplay() {
  replayAt = 0;
  replaying = false;
}
static void startReplay(const Garden &of) {
  if (grownDays(of) < 2) return;
  replayOf = &of;
  replayAt = millis() | 1;
  replaying = true;
}
static void paintNow() {
  if (replayAt) {
    uint32_t total = grownDays(*replayOf), each = constrain(8000 / total, 30, 700);
    uint32_t k = (millis() - replayAt) / each + 1;
    if (k <= total + 2500 / each) {
      uint32_t date;
      Garden then = pastGarden(*replayOf, min(k, total), date);
      paintGarden(then, date, hourNow, 0);
      return;
    }
    stopReplay();
  }
  paintGarden(garden, today, hourNow, gardenHold);
}

static const uint32_t SAVER_AFTER = 30000, SCENE_TIME = 24000;
static bool choosing() { return page == PG_SAVER; }

static void drawKeep(LGFX_Sprite &s, int top) {  // on the screensaver page: tap it to keep what is shown
  s.setFont(&fonts::Font2);
  s.setTextDatum(middle_center);
  bool kept = saverChoice == sceneNow;
  s.fillRoundRect(66, 204 - top, 108, 24, 12, kept ? s.color565(217, 119, 87) : s.color565(14, 17, 22));
  s.setTextColor(kept ? s.color565(14, 17, 22) : TFT_WHITE);
  s.drawString(kept ? "Selected" : "Select", 120, 216 - top);
  s.setTextDatum(top_left);
}

static void paintScene(int scene, uint32_t ms) {
  if (scene == ZEN) {
    if (!zenReady()) {
      showScene(0);
      return;
    }
    zenTick();
  }
  for (int top = 0; top < VIEW_H; top += BAND) {
    if (scene == ZEN) drawZen(band, top);
    else drawScene(band, top, scene, ms);
    if (choosing()) drawKeep(band, top);
    pushBand(top);
  }
}

static void paintSaver() {
  if (!choosing()) {
    if (saverChoice >= 0) {
      if (sceneNow != saverChoice) showScene(saverChoice);
    } else {
      bool back = saverDrawn && millis() - saverDrawn > 500;
      if (back || sceneNow == ZEN || millis() - sceneStart >= SCENE_TIME) showScene((sceneNow + 1) % SCENE_COUNT);
    }
  }
  paintScene(sceneNow, millis() - sceneStart);
  saverDrawn = millis();
}

// ---------------------------------------------------------------- touch

static struct {
  bool down = false, dial = false, held = false;
  int x = 0, y = 0, startX = 0, startY = 0, moved = 0;
  uint32_t since = 0;
} finger;
static bool planting = false;
// A finger played by the computer, for tests: from (x, y) to (x2, y2) over `ms`.
static struct {
  int x = 0, y = 0, x2 = 0, y2 = 0;
  uint32_t at = 0, ms = 0;
} fake;

static bool onPlantButton(int x, int y) {
  return x >= PLANT_X - 6 && x < PLANT_X + PLANT_W + 6 && y >= PLANT_Y - 8 && y < PLANT_Y + PLANT_H + 8;
}

static bool readFinger(int &x, int &y) {
  if (fake.at) {
    int32_t t = max<int32_t>(0, millis() - fake.at);
    if (t > (int32_t)fake.ms) {
      fake.at = 0;
      return false;
    }
    x = fake.x + (long)(fake.x2 - fake.x) * (long)t / (long)max<uint32_t>(1, fake.ms);
    y = fake.y + (long)(fake.y2 - fake.y) * (long)t / (long)max<uint32_t>(1, fake.ms);
    return true;
  }
  int tx, ty;
  if (!boardTouch(tx, ty)) return false;
  // From the panel's own coordinates to the way the picture is turned.
  if (rotation == 1) x = ty, y = 239 - tx;
  else if (rotation == 2) x = 239 - tx, y = 239 - ty;
  else if (rotation == 3) x = 239 - ty, y = tx;
  else x = tx, y = ty;
  return true;
}

static float radiusAt(int x, int y) { return hypotf(x - 120, y - 120); }
static float angleAt(int x, int y) { return atan2f(y - 120, x - 120) * RAD_TO_DEG; }
static float angleGap(float a, float b) {
  float d = fmodf(a - b + 540, 360) - 180;
  return fabsf(d);
}

// The little one nearest to an angle, or to a point within reach of a fingertip.
static int littleByAngle(float angle) {
  int best = -1;
  float near = 60;
  for (int i = 0; i < LITTLES; i++)
    if (little[i].used && angleGap(angle, SLOT[i]) < near) near = angleGap(angle, SLOT[i]), best = i;
  return best;
}
static int littleAt(int x, int y) {
  int best = -1;
  float near = 30;
  for (int i = 0; i < LITTLES; i++)
    if (little[i].used && hypotf(x - little[i].x, y - little[i].y) < near) near = hypotf(x - little[i].x, y - little[i].y), best = i;
  return best;
}
static bool onMascot(int x, int y) { return radiusAt(x, y - 0) < 58 && y < 160; }

static void tapped(int x, int y) {
  if (lowBox) {
    closeLow();
  } else if (recapBox) {
    closeRecap();
  } else if (cardBox || q.active || flashUntil) {
    return;  // their own buttons
  } else if (page == PG_STATUS) {
    int i = littleAt(x, y);
    if (i >= 0) openDetail(little[i].row);
  } else if (page == PG_SAVER) {
    if (y >= 196 && x >= 56 && x < 184) {  // Select
      saverChoice = saverChoice == sceneNow ? -1 : sceneNow;
      prefs.putChar("saver", saverChoice);
      directDirty = true;
    } else {
      showScene((sceneNow + 1) % SAVER_ITEMS);
    }
  } else if (page == PG_GARDEN && !reading) {
    if (replayAt) stopReplay();
    else if (x >= JAR_X - 12 && y >= JAR_Y - 10 && y < JAR_Y + 46) openJar(true);
    else if (y >= VIEW_H - 46) startReplay(garden);
  }
}

static void swiped(int dx, int dy) {
  if (covered() || reading) return;
  if (abs(dx) > abs(dy)) {
    if (page == PG_SAVER) setPage(PG_MORE);
    else if (page == PG_BLE) setPage(PG_MORE);
    else stepPage(dx < 0 ? 1 : -1);
  } else if (page == PG_SAVER) {
    setPage(PG_STATUS);
  }
}

static void pollTouch() {
  static int hits = 0, misses = 0;
  int x, y;
  uint32_t now = millis();
  if (readFinger(x, y)) {
    misses = 0;
    finger.x = x;
    finger.y = y;
    if (!finger.down) {
      if (++hits >= 2) {
        finger.down = true;
        finger.dial = finger.held = false;
        blockTouch = false;  // a new press: a question may have asked to ignore a finger that was not there
        finger.startX = x;
        finger.startY = y;
        finger.moved = 0;
        finger.since = now;
        if (saverShowing) {  // the first touch only wakes the screen
          saverShowing = false;
          directDirty = true;
          blockTouch = true;
          show(views[PG_STATUS], true);
          lv_obj_invalidate(lv_scr_act());
        }
        quietSince = now;
        if (ecoSleep) blockTouch = true;
        if (!blockTouch && recapDue() && !q.active && !flashUntil && !passkey) {
          openRecap();
          blockTouch = true;
        }
        planting = !blockTouch && !covered() && page == PG_GARDEN && !reading && !garden.planted && today && onPlantButton(x, y);
      }
    } else {
      finger.moved = max(finger.moved, (int)hypotf(x - finger.startX, y - finger.startY));
      // Sliding sideways is a swipe, not a press on what was under the finger: the row or button lets go of it.
      if (!covered() && (page == PG_MORE || page == PG_BLE || reading) && abs(x - finger.startX) > 16 &&
          abs(x - finger.startX) > abs(y - finger.startY))
        lv_indev_wait_release(lv_indev_get_next(NULL));
      // Around the rim: a dial. It has to stay near the edge, so a swipe across the middle is not one.
      if (!blockTouch && !covered() && page == PG_STATUS) {
        if (!finger.dial && radiusAt(finger.startX, finger.startY) > 72 && radiusAt(x, y) > 72 && finger.moved > 24 &&
            angleGap(angleAt(x, y), angleAt(finger.startX, finger.startY)) > 24)
          finger.dial = true;
        if (finger.dial && radiusAt(x, y) < 55) finger.dial = false, picked = -1;
        if (finger.dial) picked = littleByAngle(angleAt(x, y));
        if (!finger.dial && !finger.held && finger.moved < 14 && now - finger.since > 700 && onMascot(x, y)) {
          finger.held = true;
          openSummary();
          blockTouch = true;  // the card ignores this finger
        }
      }
    }
  } else {
    hits = 0;
    if (finger.down && ++misses >= 3) {
      finger.down = false;
      int dx = finger.x - finger.startX, dy = finger.y - finger.startY;
      if (!blockTouch) {
        if (finger.dial) {  // let go on a little one: open it
          if (picked >= 0 && little[picked].used && !covered()) openDetail(little[picked].row);
        } else if (!finger.held && finger.moved < 16) {
          tapped(finger.x, finger.y);
        } else if (!finger.held && max(abs(dx), abs(dy)) > 55 && (page != PG_MORE || abs(dx) > 2 * abs(dy))) {
          swiped(dx, dy);
        }
      }
      finger.dial = false;
      picked = -1;
      blockTouch = false;
      planting = false;
    }
  }

  gardenHold = 0;
  if (planting && finger.down) {
    if (q.active || page != PG_GARDEN || !onPlantButton(finger.x, finger.y)) {
      planting = false;
    } else {
      gardenHold = now - finger.since;
      if (gardenHold >= PLANT_HOLD) {
        planting = false;
        gardenHold = 0;
        plantSeed();
      }
    }
  }
}

static void readTouch(lv_indev_drv_t *, lv_indev_data_t *data) {
  data->point.x = finger.x;
  data->point.y = finger.y;
  data->state = finger.down && !blockTouch ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}

static void flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *pixels) {
  int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
  if (shooting) dumpRect(a->x1, a->y1, w, h, (const uint16_t *)pixels);
  lcd.pushImage(a->x1, a->y1, w, h, (const lgfx::swap565_t *)pixels);
  lv_disp_flush_ready(drv);
}

// ---------------------------------------------------------------- serial

static int split(const String &line, String *parts, int maxParts) {
  int n = 0, start = 0;
  while (n < maxParts - 1) {
    int tab = line.indexOf('\t', start);
    if (tab < 0) break;
    parts[n++] = line.substring(start, tab);
    start = tab + 1;
  }
  parts[n++] = line.substring(start);
  return n;
}

static bool painted() { return !covered() && ((page == PG_GARDEN && !reading) || page == PG_SAVER || saverShowing); }

static void screenshot() {
  shooting = true;
  Serial.printf("SHOT %d %d\n", W, H);
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(NULL);
  if (painted()) {
    if (page == PG_GARDEN) paintNow();
    else paintScene(sceneNow, millis() - sceneStart);
  }
  shooting = false;
  directDirty = true;
  Serial.println("END");
}

static void tell(const String &line) {
  Serial.println(line);
  bleSend(line);
}

static void onHello(bool wireless) {
  lv_mem_monitor_t pool;
  lv_mem_monitor(&pool);
  char hello[160];
  snprintf(hello, sizeof(hello), "HELLO companion 1 0 %d up=%lus reset=%d board=" BOARD_ID " screen=gc9a01 touch=%d imu=%d heap=%u ui=%u",
           SCENE_COUNT, (unsigned long)(millis() / 1000), (int)esp_reset_reason(), touchSeen, imu != 0,
           (unsigned)ESP.getFreeHeap(), (unsigned)pool.free_size);
  if (wireless) bleSend(hello);
  else Serial.println(hello);
}

static void onJarLine(const String *p) {
  static uint32_t askedAt = 0;
  uint32_t newest = strtoul(p[2].c_str(), NULL, 10);
  if (!p[1].toInt()) {
    jarCount = jarHave = jarNewest = 0;
    markJar();
    if (reading) openJar(false);
  } else if (newest != jarHave && (!askedAt || millis() - askedAt > 4000)) {
    askedAt = millis() | 1;
    tell("J?");
  }
}

static void onNoteLine(const String *p) {
  int i = p[1].toInt(), count = constrain(p[2].toInt(), 0, MAX_NOTES);
  if (i < 0 || i >= count) return;
  notes[i].label = p[4];
  notes[i].text = p[5];
  if (i == count - 1) {
    jarCount = count;
    jarHave = jarNewest = strtoul(p[3].c_str(), NULL, 10);
    markJar();
    directDirty = true;
  }
}

// a pretend garden: saves nothing
static void onPeek(const String *p) {
  Garden pretend;
  pretend.planted = p[1].toInt() ? 1 : 0;
  pretend.days = p[1].toInt();
  pretend.trees = p[5].toInt();
  shooting = true;
  Serial.printf("SHOT %d %d\n", W, VIEW_H);
  paintGarden(pretend, 20270000 + p[2].toInt() * 100 + p[3].toInt(), p[4].toInt(), 0);
  shooting = false;
  directDirty = true;
  Serial.println("END");
}

static void onBatSim(const String *p) {
  bat.simulated = p[1].toInt() > 0;
  if (bat.simulated) {
    bat.mv = p[1].toInt();
    bat.pct = batPercent(bat.mv);
    bat.usb = p[2].toInt();
    bat.charger = false;
  } else {
    bat.sampled = 0;
    bat.pct = -1;
  }
}

static void handleLine(const String &text, bool wireless) {
  String p[12];
  int n = split(text, p, 12);
  if (!wireless) cableHeardAt = millis() | 1;
  if (p[0] != "?" && p[0] != "AUTH") heardAt = millis() | 1;
  // Screenshots, tests and the key are for the cable only.
  if (wireless && (p[0] == "KEY" || p[0] == "SHOT" || p[0] == "PEEK" || p[0] == "SCENE" || p[0] == "LETTER" || p[0] == "ROT" || p[0] == "FINGER" ||
                   p[0] == "TOUCH?" || p[0] == "BATSIM" || p[0] == "ECO" || p[0] == "TILT?"))
    return;
  if (p[0] == "ENROLL") {
    if (wireless) bleEnroll();
  } else if (p[0] == "AUTH" && n >= 2) {
    if (wireless && bleHasKey) bleSend("AUTH\t" + sign("A|" + p[1]));
  } else if (p[0] == "KEY" && n >= 2) {
    bool ok = bleSetKey(p[1]);
    Serial.printf("KEY\t%s\t%s\n", ok ? "ok" : "bad", NimBLEDevice::getAddress().toString().c_str());
  } else if (p[0] == "?") {
    onHello(wireless);
  } else if (p[0] == "S" && n >= 5) {
    if (p[1] != state && p[1] == "ask" && page != PG_STATUS) setPage(PG_STATUS);  // whatever you look at stays, unless Claude needs you
    if (p[1] != state) quietSince = millis();
    state = p[1];
    title = p[2];
    detail = p[3];
    sessions = p[4].toInt();
    if (!sessions) rowCount = 0;
  } else if (p[0] == "A") {
    setRows(p, n);
  } else if (p[0] == "M") {
    String m[10];
    if (split(text, m, 10) == 10) {
      updateMonitor(m[1].toInt(), m[2].toInt(), m[3].toInt(), m[4].toInt(), m[5].toInt(), m[6].toInt());
      pcAt = millis();
    }
  } else if (p[0] == "U" && n >= 12) {
    usage.sPct = p[1].toInt();
    usage.sSecs = p[2].toInt();
    usage.wPct = p[3].toInt();
    usage.week = p[4];
    usage.model = p[6];
    usage.ctx = p[7].toInt();
    usage.at = millis();
  } else if (p[0] == "J" && n >= 3) {
    onJarLine(p);
  } else if (p[0] == "N" && n >= 6) {
    onNoteLine(p);
  } else if (p[0] == "W" && n >= 2) {
    recap.number = strtoul(p[1].c_str(), NULL, 10);
    if (n >= 8) {
      recap.minutes = p[2].toInt();
      recap.tasks = p[3].toInt();
      recap.waiting = p[5];
    }
  } else if (p[0] == "G" && n >= 4) {
    gardenDate(p[1].toInt(), p[2].toInt(), p[3] == "1");
  } else if (p[0] == "PEEK" && n >= 6) {
    onPeek(p);
  } else if (p[0] == "SCENE" && n >= 3) {  // a scene at a given tenth of a second
    shooting = true;
    Serial.printf("SHOT %d %d\n", W, VIEW_H);
    paintScene(constrain(p[1].toInt(), 0, SCENE_COUNT - 1), p[2].toInt() * 100UL);
    shooting = false;
    directDirty = true;
    Serial.println("END");
  } else if (p[0] == "FINGER" && n >= 6) {  // for tests: FINGER x y x2 y2 ms
    fake.x = p[1].toInt(), fake.y = p[2].toInt(), fake.x2 = p[3].toInt(), fake.y2 = p[4].toInt();
    fake.ms = n >= 6 ? p[5].toInt() : 100;
    fake.at = millis() | 1;
  } else if (p[0] == "ROT" && n >= 2) {
    turnScreen(p[1].toInt());
    Serial.printf("ROT %d\n", rotation);
  } else if (p[0] == "TOUCH?") {
    Serial.printf("TOUCH %d %d down=%d seen=%d\n", finger.x, finger.y, finger.down, touchSeen);
  } else if (p[0] == "TILT?") {
    int x = 0, y = 0, z = 0;
    bool ok = boardTilt(x, y, z);
    Serial.printf("TILT %d %d %d ok=%d down=%d\n", x, y, z, ok, faceDown);
  } else if (p[0] == "BAT?") {
    Serial.printf("BAT %d mV %d%% usb=%d charger=%d sim=%d\n", bat.mv, bat.pct, bat.usb, bat.charger, bat.simulated);
  } else if (p[0] == "BATSIM" && n >= 3) {
    onBatSim(p);
  } else if (p[0] == "ECO" && n >= 3) {
    batSaver = p[1].toInt();
    ECO_AFTER = p[2].toInt() * 1000UL;
  } else if (p[0] == "LETTER") {
    Serial.print(LETTER);
  } else if (p[0] == "PAGE?") {
    tell(String("V\t") + PAGE_NAME[page]);
  } else if (p[0] == "PAGE" && n >= 2) {
    setPage(constrain(p[1].toInt(), 0, PAGE_COUNT - 1));
  } else if (p[0] == "T" && n >= 5) {
    cDone = p[1].toInt();
    cTools = p[2].toInt();
    cAllow = p[3].toInt();
    cDeny = p[4].toInt();
  } else if (p[0] == "P" && n >= 6) {
    askQuestion(p[1], p[2], p[3], p[4] == "1", p[5].toInt());
  } else if (p[0] == "X" && n >= 2) {
    if (q.active && q.id == p[1]) {
      q.active = false;
      directDirty = true;
      show(ask, false);
    }
  } else if (p[0] == "RELOAD") {
    Serial.printf("OK %d\n", SCENE_COUNT);
  } else if (p[0] == "SHOT") {
    screenshot();
  }
}

static void handleSerial() {
  static String buffer;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      handleLine(buffer, false);
      buffer = "";
    } else if (c != '\r' && buffer.length() < 700) {
      buffer += c;
    }
  }
}

static void handleBle() {
  static String buffer;
  if (bleDropped) {
    bleDropped = false;
    buffer = "";
    xStreamBufferReset(bleIn);
    if (q.active) {
      q.active = false;
      directDirty = true;
      show(ask, false);
    }
  }
  char c;
  while (xStreamBufferReceive(bleIn, &c, 1, 0) == 1) {
    if (c == '\n') {
      handleLine(buffer, true);
      buffer = "";
    } else if (c != '\r' && buffer.length() < 700) {
      buffer += c;
    }
  }
}

// ---------------------------------------------------------------- main

void setup() {
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);
  Serial.setTimeout(2000);
  pinMode(BOOT_BUTTON, INPUT_PULLUP);
  prefs.begin("companion");
  rotation = prefs.getUChar("rot", 0) & 3;
  lcd.start(rotation);
  touchBegin();
  tiltBegin();
  level = min<int>(prefs.getUChar("level", 2), 2);
  faceSleep = prefs.getBool("face", true);
  jarSeen = prefs.getUInt("jar", 0);
  saverChoice = constrain((int)prefs.getChar("saver", -1), -1, SAVER_ITEMS - 1);
  batSaver = prefs.getBool("batsave", false);
  batBegin();
  lcd.setBrightness(SCREEN_LEVEL[level]);
  lcd.fillScreen(TFT_BLACK);
  band.setColorDepth(16);
  band.createSprite(W, BAND);
  critterBuf = (lv_color_t *)calloc(112 * 112, sizeof(lv_color_t));

  lv_init();
  static lv_color_t draw[240 * 24];
  static lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer, draw, NULL, 240 * 24);
  static lv_disp_drv_t display;
  lv_disp_drv_init(&display);
  display.hor_res = W;
  display.ver_res = H;
  display.flush_cb = flush;
  display.draw_buf = &buffer;
  lv_disp_t *disp = lv_disp_drv_register(&display);
  lv_theme_default_init(disp, C_CLAY, C_BLUE, true, &lv_font_montserrat_14);
  static lv_indev_drv_t input;
  lv_indev_drv_init(&input);
  input.type = LV_INDEV_TYPE_POINTER;
  input.read_cb = readTouch;
  lv_indev_drv_register(&input);
  bleNameSet();
  buildUi();

  loadGarden();
  bleBegin();
  // Which way the sensor reads with the screen up: most likely how it lies when first switched on.
  int x, y, z;
  faceSign = prefs.getChar("faceup", 0);
  if (!faceSign && boardTilt(x, y, z) && abs(z) > 750) {
    faceSign = z > 0 ? 1 : -1;
    prefs.putChar("faceup", faceSign);
  }
  if (!faceSign) faceSign = 1;
}

static void checkLink(uint32_t now) {
  // The computer speaks every few seconds: silence means the screen is on its own.
  if (heardAt && (int32_t)(now - heardAt) > 15000) {  // heardAt may be a millisecond ahead of now
    heardAt = 0;
    state = "sleep";
    title = "zzz";
    detail = "No computer connected";
    sessions = rowCount = 0;
    closeCard();
    quietSince = now;
  }
}

static void raisePairingScreen() {
  if (passkey && page != PG_BLE) {  // a pairing code must be seen
    uint32_t open = pairingUntil;
    setPage(PG_BLE);
    pairingUntil = open;
  }
}

static void updateIdleScenes(uint32_t now) {
  bool idleScenes = page == PG_STATUS && !covered() && heardAt && quiet(state) && now - quietSince > SAVER_AFTER;
  if (idleScenes != saverShowing) {
    saverShowing = idleScenes;
    directDirty = true;
    show(views[PG_STATUS], page == PG_STATUS && !idleScenes);
  }
}

static void refreshPage(uint32_t now) {
  static uint32_t lastFrame = 0;
  if (now - lastFrame >= 50) {
    lastFrame = now;
    if (q.active) {
      lv_arc_set_value(askCount, now - q.start < q.timeout ? 100 - (uint64_t)(now - q.start) * 100 / q.timeout : 0);
    } else if (cardBox) {
      updateCard();
    } else if (page == PG_STATUS && !saverShowing) {
      updateStatus();
    } else if (page == PG_STATS) {
      updateStats();
    }
    if (page == PG_MONITOR) show(monBody, pcAt && now - pcAt < 5000);
    if (page == PG_BLE) updateBle();
  }
}

static void updateBrightness(uint32_t now) {
  static uint32_t lastLight = 0;
  if (now - lastLight >= 20) {
    lastLight = now;
    if (state != "ask") needsSince = 0;
    else if (!needsSince) needsSince = now | 1;
    if (finger.down) touchedAt = now;
    bool night = today && (hourNow >= NIGHT_FROM || hourNow < NIGHT_UNTIL);
    bool nagging = needsSince && now - needsSince >= NAG_AFTER;
    bool awake = q.active || passkey || nagging || (touchedAt && now - touchedAt < 15000);
    static int screen = -1;
    int want = faceDown || ecoSleep ? 0 : night && !awake ? SCREEN_LEVEL[level] / 4 : SCREEN_LEVEL[level];
    if (want != screen) lcd.setBrightness(screen = want);
  }
}

static void paintDirect(uint32_t now) {
  static uint32_t lastDirect = 0;
  if (!ecoSleep && !faceDown && painted() && now - lastDirect >= 60) {
    lastDirect = now;
    bool redraw = directDirty;
    if (redraw) lv_refr_now(NULL);  // let LVGL clear first, then paint over it
    directDirty = false;
    if (page == PG_GARDEN) paintNow();
    else paintSaver();
  }
}

void loop() {
  handleSerial();
  handleBle();
  handleMotion();
  handlePower();
  static uint32_t lastTouch = 0;
  uint32_t now = millis();
  if (now - lastTouch >= 10) {
    lastTouch = now;
    pollTouch();
  }
  now = millis();
  if (q.active && now - q.start >= q.timeout) answer("pc");
  checkLink(now);
  if (passkey) closeRecap();
  if (zen.sand && saverChoice != ZEN && !(choosing() && sceneNow == ZEN)) zenFree();
  raisePairingScreen();
  if (flashUntil && now >= flashUntil) {
    flashUntil = 0;
    directDirty = true;
    show(flashBox, false);
  }

  updateIdleScenes(now);

  refreshPage(now);
  updateBrightness(now);
  lv_timer_handler();

  paintDirect(now);
  delay(ecoSleep || faceDown ? 40 : 2);
}
