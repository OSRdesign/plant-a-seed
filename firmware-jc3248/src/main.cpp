// Claude Code companion for the Guition JC3248W535EN: LVGL interface, touch, garden, sound. The screen turns
// four ways. It began as a copy of the Waveshare's firmware (firmware-waveshare) and goes its own way.
//
// Same serial protocol as firmware/src/main.cpp (the dongle), plus:
//   U sPct sSecs wPct wText ageSecs model ctxPct cost added removed minutes    usage (-1 = unknown)
//   A row...                    sessions and subagents, each depth/state/name/activity/seconds split by 0x1F
//   E long|context              a moment worth a signal
//   J count newest | N i count newest label text    Claude's notes; the screen asks for them with "J?"
//   R workMin waitMin strip slot    today: one of . w y for each ten minutes
//   W number [awayMin tasks projects waiting before now]    recap, shown at the next touch; "W!" = seen
//   AUTH nonce | KEY hex        wireless proof and (USB only) wireless key, see ble.h
//   SHOT / PEEK answer with run-length encoded rectangles ("R x y w h", then count:colour pairs for each row)
#include <Arduino.h>
#include <Preferences.h>
#include <lvgl.h>

#include "../../firmware/src/letter.h"
// The mascot: the T-Display's drawing at 128x128, run-length packed by assets/make_mascot.py.
extern const uint8_t mascotData[] asm("_binary_assets_mascot_bin_start");
#include "board.h"

static bool tall() { return H > W; }  // held upright
// Pixels per unit of the dongle's 160x80 picture, for the garden and the scenes.
static float unit() { return tall() ? 8 / 3.0f : 3.0f; }

static Panel lcd;
static Preferences prefs;
static bool sdOk = false;

#include "ble.h"
#include "battery.h"
#include "sound.h"
#include "garden.h"
#include "scenes.h"
#include "zen.h"

// Tab order on screen differs from the page numbers, which match the dongle's protocol.
enum Page { PG_STATUS, PG_MONITOR, PG_STATS, PG_SAVER, PG_GARDEN, PAGE_COUNT };
static const int TAB_PAGE[] = {PG_STATUS, PG_MONITOR, PG_STATS, PG_GARDEN, PG_SAVER};
static const char *TAB_NAME[] = {"Claude", "PC", "Stats", "Garden", "More"};
static const char *PAGE_NAME[] = {"status", "monitor", "stats", "saver", "garden"};
static int page = PG_STATUS;
static uint8_t rotation = 1;

// Low, medium, high. Between NIGHT_FROM and NIGHT_UNTIL the screen drops to a quarter.
static const uint8_t SCREEN_LEVEL[] = {60, 130, 225};
static const int NIGHT_FROM = 22, NIGHT_UNTIL = 7;
static const uint32_t NAG_AFTER = 120000;  // how long Claude waits before the screen insists
static uint8_t level = 2;
static uint32_t touchedAt = 0, needsSince = 0;

static String state = "sleep", title = "zzz", detail = "waiting for Claude";
static int sessions = 0;
static long cDone = 0, cTools = 0, cAllow = 0, cDeny = 0;
static uint32_t stateSince = 0, quietSince = 0, pcAt = 0;

static struct {
  int sPct = -1, wPct = -1, ctx = -1, added = 0, removed = 0, minutes = -1;
  long sSecs = -1, age = -1;
  String week, model, cost;
  uint32_t at = 0;
} usage;

// When the session limit is reached at the present pace, if before it resets.
static String fullAt;
static int fullIn = -1;  // minutes

static struct {
  bool active = false, allowable = false;
  String id;
  uint32_t start = 0, timeout = 20000;
} q;

static bool saverShowing = false, shooting = false, directDirty = true;
enum More { MORE_MENU, MORE_BLE, MORE_SCENES };  // what the More tab shows
static int more = MORE_MENU;
static uint32_t heardAt = 0;  // when the computer last said something

static void setPage(int next);
static lv_obj_t *lowBox = NULL, *batLabel;  // the low-battery warning, the percent on the status page
static bool ecoSleep = false;                // eco mode has the screen off
static void buildBattery(int y);
static bool quiet(const String &s) { return s == "idle" || s == "sleep"; }
static void stopReplay();
static void answer(const char *what);
static void tell(const String &line);

// ---------------------------------------------------------------- colours and widgets

#define C_BG lv_color_hex(0x0E1116)
#define C_CARD lv_color_hex(0x1A2029)
#define C_TRACK lv_color_hex(0x2B3442)
#define C_BAR lv_color_hex(0x161B23)
#define C_TEXT lv_color_hex(0xF2F4F8)
#define C_MUTED lv_color_hex(0x98A2B3)
#define C_CLAY lv_color_hex(0xD97757)
#define C_GREEN lv_color_hex(0x5ADC78)
#define C_YELLOW lv_color_hex(0xFFD640)
#define C_RED lv_color_hex(0xFF8A8A)
#define C_BLUE lv_color_hex(0x5AAAFF)

// lv_obj_set_style_* redraws even when nothing changes: these only touch what differs.
static void setColourIf(lv_obj_t *o, lv_style_prop_t prop, lv_color_t c, lv_style_selector_t sel = 0) {
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(o, prop, &v, sel) == LV_STYLE_RES_FOUND && v.color.full == c.full) return;
  v.color = c;
  lv_obj_set_local_style_prop(o, prop, v, sel);
}
static void alignIf(lv_obj_t *o, lv_align_t a, lv_coord_t x, lv_coord_t y) {
  if (lv_obj_get_style_align(o, 0) == a && lv_obj_get_style_x(o, 0) == x && lv_obj_get_style_y(o, 0) == y) return;
  lv_obj_align(o, a, x, y);
}

// Layouts are written in logical units, three quarters of the pixels: 360x240 (or 240x360), so that text and
// controls are as large to the finger and the eye as this screen allows.
static int S(int v) { return v * 4 / 3; }
#define LW (W * 3 / 4)
#define LH (H * 3 / 4)
#define LV (VIEW_H * 3 / 4)
static void sPos(lv_obj_t *o, int x, int y) { lv_obj_set_pos(o, S(x), S(y)); }
static void sSize(lv_obj_t *o, int w, int h) { lv_obj_set_size(o, S(w), S(h)); }
static void sWidth(lv_obj_t *o, int w) { lv_obj_set_width(o, S(w)); }
static void sHeight(lv_obj_t *o, int h) { lv_obj_set_height(o, S(h)); }
static void sX(lv_obj_t *o, int x) { lv_obj_set_x(o, S(x)); }
static void sY(lv_obj_t *o, int y) { lv_obj_set_y(o, S(y)); }
static void sAlign(lv_obj_t *o, lv_align_t a, int x, int y) { alignIf(o, a, S(x), S(y)); }
static void sClick(lv_obj_t *o, int by) { lv_obj_set_ext_click_area(o, S(by)); }

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t colour, int radius) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  sPos(o, x, y);
  sSize(o, w, h);
  lv_obj_set_style_bg_color(o, colour, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, S(radius), 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h) { return box(parent, x, y, w, h, C_CARD, 12); }

static lv_obj_t *text(lv_obj_t *parent, int x, int y, const lv_font_t *font, lv_color_t colour, const char *s = "") {
  lv_obj_t *l = lv_label_create(parent);
  sPos(l, x, y);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, colour, 0);
  lv_label_set_text(l, s);
  return l;
}

// Only touch a label when it changes: every set_text costs a redraw.
static void put(lv_obj_t *label, const String &s) {
  if (strcmp(lv_label_get_text(label), s.c_str())) lv_label_set_text(label, s.c_str());
}

static void show(lv_obj_t *o, bool visible) {
  if (visible == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (visible) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *bar(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *b = lv_bar_create(parent);
  sPos(b, x, y);
  sSize(b, w, h);
  lv_obj_set_style_bg_color(b, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(b, C_CLAY, LV_PART_INDICATOR);
  return b;
}

// ---------------------------------------------------------------- screens

static lv_obj_t *views[PAGE_COUNT], *tabs[PAGE_COUNT], *tabLabels[PAGE_COUNT], *tabBar;

static lv_obj_t *stTitle, *stDetail, *stTime, *stSessions, *stDots[6], *stActivity, *critter;
static lv_color_t critterBuf[128 * 128];

static const int MAX_ROWS = 8;
static lv_obj_t *stSingle, *stList, *rowBox[MAX_ROWS], *rowDot[MAX_ROWS], *rowName[MAX_ROWS], *rowWhat[MAX_ROWS], *rowTime[MAX_ROWS];
static struct {
  String state;
  long secs = 0;
} rowInfo[MAX_ROWS];
static int rowCount = 0;
static uint32_t rowsAt = 0;

static lv_obj_t *monWait, *monBody, *arcRam, *arcDisk, *ramValue, *diskValue, *cpuLabel, *gpuLabel, *downLabel, *upLabel;
static lv_obj_t *cpuChart, *netChart;
static lv_chart_series_t *cpuSeries, *netSeries;

static lv_obj_t *sPct, *sBar, *sReset, *sAge, *wPct, *wBar, *wReset, *tile[4], *modelLabel, *ctxPct, *ctxBar, *costLabel, *linesLabel, *timeLabel;

static lv_obj_t *ask, *askCount, *askTool, *askBox, *askText, *askHint, *allowBtn, *allowFill, *allowLabel;
static lv_obj_t *flashBox, *flashLabel;
static uint32_t flashUntil = 0, allowHeld = 0;

static void onTab(lv_event_t *e) { setPage((int)(intptr_t)lv_event_get_user_data(e)); }

// The brake: hold, and the computer stops Claude at its next step.
static const uint32_t BRAKE_HOLD = 800;
static lv_obj_t *brakeBtn, *brakeFill, *brakeLabel;
static uint32_t brakeHeld = 0;
static bool brakePulled = false;

static void onBrake(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (brakePulled) return;
  if (code == LV_EVENT_PRESSED) {
    brakeHeld = millis();
  } else if (code == LV_EVENT_PRESSING && brakeHeld) {
    uint32_t held = millis() - brakeHeld;
    sWidth(brakeFill, min<uint32_t>(104, held * 104 / BRAKE_HOLD));
    if (held >= BRAKE_HOLD) {
      brakeHeld = 0;
      brakePulled = true;
      sWidth(brakeFill, 104);
      put(brakeLabel, "Stopping...");
      tell("B");
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    brakeHeld = 0;
    sWidth(brakeFill, 0);
  }
}

static void buildStatus(lv_obj_t *v) {
  lv_obj_t *c = tall() ? card(v, 8, 8, 224, 104) : card(v, 8, 8, 120, 188);
  critter = lv_canvas_create(c);
  lv_canvas_set_buffer(critter, critterBuf, 128, 128, LV_IMG_CF_TRUE_COLOR);
  sPos(critter, tall() ? 8 : 12, tall() ? 4 : 40);
  lv_canvas_fill_bg(critter, C_CARD, LV_OPA_COVER);
  stTime = text(c, 0, 24, &lv_font_montserrat_16, C_MUTED);
  batLabel = text(c, 0, 7, &lv_font_montserrat_16, C_MUTED);
  sWidth(batLabel, 120);
  lv_obj_set_style_text_align(batLabel, LV_TEXT_ALIGN_CENTER, 0);
  sWidth(stTime, 120);
  lv_obj_set_style_text_align(stTime, LV_TEXT_ALIGN_CENTER, 0);
  if (tall()) {  // the mascot on the left, a third of the screen at most; the rest beside it
    sPos(batLabel, 112, 8);
    sWidth(batLabel, 104);
    sPos(stTime, 112, 28);
    sWidth(stTime, 104);
  }

  stSingle = box(v, 0, 0, LW, LV - 4, C_BG, 0);
  lv_obj_move_background(stSingle);
  stTitle = text(stSingle, tall() ? 0 : 140, tall() ? 120 : 12, &lv_font_montserrat_32, C_CLAY);
  if (tall()) {
    sWidth(stTitle, LW);
    lv_obj_set_style_text_align(stTitle, LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_obj_t *d = tall() ? card(stSingle, 8, 154, 224, 142) : card(stSingle, 140, 48, LW - 148, 120);
  stDetail = text(d, 10, tall() ? 6 : 8, &lv_font_montserrat_18, C_TEXT);
  sSize(stDetail, tall() ? 204 : LW - 168, tall() ? 128 : 106);
  lv_label_set_long_mode(stDetail, LV_LABEL_LONG_WRAP);
  stSessions = text(stSingle, tall() ? 12 : 140, tall() ? 306 : 176, &lv_font_montserrat_16, C_MUTED);
  for (int i = 0; i < 6; i++) stDots[i] = box(stSingle, (tall() ? 150 : 230) + i * 13, tall() ? 309 : 179, 8, 8, C_CLAY, 4);
  // With several things running, a list takes the place of the single status.
  stList = tall() ? box(v, 8, 120, 224, 196, C_BG, 0) : box(v, 136, 8, LW - 140, 188, C_BG, 0);
  lv_obj_add_flag(stList, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(stList, LV_DIR_VER);
  lv_obj_set_style_width(stList, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(stList, C_MUTED, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(stList, LV_OPA_50, LV_PART_SCROLLBAR);
  for (int i = 0; i < MAX_ROWS; i++) {
    rowBox[i] = box(stList, 0, i * 38, tall() ? 218 : LW - 146, 35, C_CARD, 8);
    rowDot[i] = box(rowBox[i], 8, 8, 8, 8, C_CLAY, 4);
    rowName[i] = text(rowBox[i], 22, 4, &lv_font_montserrat_16, C_TEXT);
    rowTime[i] = text(rowBox[i], 0, 0, &lv_font_montserrat_14, C_MUTED);
    rowWhat[i] = text(rowBox[i], 22, 20, &lv_font_montserrat_14, C_MUTED);
    lv_label_set_long_mode(rowName[i], LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(rowWhat[i], LV_LABEL_LONG_DOT);
    show(rowBox[i], false);
  }
  show(stList, false);
  brakeBtn = box(c, tall() ? 112 : 8, tall() ? 58 : 140, 104, tall() ? 38 : 40, lv_color_hex(0x3A1F25), 12);
  lv_obj_add_flag(brakeBtn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(brakeBtn, LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_add_event_cb(brakeBtn, onBrake, LV_EVENT_ALL, NULL);
  lv_obj_set_style_clip_corner(brakeBtn, true, 0);
  brakeFill = box(brakeBtn, 0, 0, 0, 40, lv_color_hex(0x6A2A36), 0);
  brakeLabel = text(brakeBtn, 0, 0, &lv_font_montserrat_16, C_RED, "Hold to stop");
  lv_obj_center(brakeLabel);
  show(brakeBtn, false);
  stActivity = box(v, 0, LV - 3, 60, 3, C_CLAY, 1);
}

static lv_obj_t *gauge(lv_obj_t *v, int x, const char *name, lv_color_t colour, lv_obj_t **value) {
  const int w = tall() ? 108 : 168;
  lv_obj_t *c = card(v, x, 8, w, 116);
  lv_obj_t *a = lv_arc_create(c);
  sSize(a, 102, 102);
  sPos(a, (w - 102) / 2, 8);
  lv_arc_set_bg_angles(a, 135, 45);
  lv_arc_set_range(a, 0, 100);
  lv_arc_set_value(a, 0);
  lv_obj_remove_style(a, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(a, S(10), LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, S(10), LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_arc_color(a, colour, LV_PART_INDICATOR);
  *value = text(c, 0, 40, &lv_font_montserrat_28, C_TEXT);
  sWidth(*value, w);
  lv_obj_set_style_text_align(*value, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *u = text(c, 0, 66, &lv_font_montserrat_14, C_MUTED, "GB free");
  sWidth(u, w);
  lv_obj_set_style_text_align(u, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *n = text(c, 0, 98, &lv_font_montserrat_16, C_TEXT, name);
  sWidth(n, w);
  lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
  return a;
}

static lv_obj_t *spark(lv_obj_t *parent, int x, int y, lv_color_t colour, lv_chart_series_t **series) {
  lv_obj_t *c = lv_chart_create(parent);
  lv_obj_remove_style_all(c);
  sPos(c, x, y);
  sSize(c, tall() ? 204 : 154, tall() ? 28 : 24);
  lv_obj_set_style_line_width(c, 2, LV_PART_ITEMS);
  lv_obj_set_style_size(c, 0, LV_PART_INDICATOR);
  lv_chart_set_div_line_count(c, 0, 0);
  lv_chart_set_point_count(c, 30);
  lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE);
  *series = lv_chart_add_series(c, colour, LV_CHART_AXIS_PRIMARY_Y);
  return c;
}

static void buildMonitor(lv_obj_t *v) {
  monWait = text(v, 0, 92, &lv_font_montserrat_18, C_MUTED, "No data from the computer");
  sWidth(monWait, LW);
  lv_obj_set_style_text_align(monWait, LV_TEXT_ALIGN_CENTER, 0);
  monBody = box(v, 0, 0, LW, LV, C_BG, 0);
  arcRam = gauge(monBody, 8, "Memory", C_GREEN, &ramValue);
  arcDisk = gauge(monBody, tall() ? 124 : 184, "Disk", C_BLUE, &diskValue);
  lv_obj_t *c = card(monBody, 8, 130, LW - 16, tall() ? 148 : 68);
  cpuLabel = text(c, 10, 7, &lv_font_montserrat_16, C_MUTED);
  gpuLabel = text(c, tall() ? 10 : 180, tall() ? 58 : 7, &lv_font_montserrat_16, C_MUTED);
  cpuChart = spark(c, 10, tall() ? 24 : 26, C_CLAY, &cpuSeries);
  netChart = spark(c, tall() ? 10 : 180, tall() ? 76 : 26, lv_color_hex(0xB794F6), &netSeries);
  downLabel = text(c, 10, tall() ? 110 : 52, &lv_font_montserrat_16, C_MUTED);
  upLabel = text(c, tall() ? 10 : 180, tall() ? 128 : 52, &lv_font_montserrat_16, C_MUTED);
}

static void window(lv_obj_t *v, int y, const char *name, lv_obj_t **pct, lv_obj_t **b, lv_obj_t **reset) {
  lv_obj_t *c = card(v, 8, y, LW - 16, 70);
  text(c, 12, 10, &lv_font_montserrat_18, C_TEXT, name);
  *pct = text(c, 0, 0, &lv_font_montserrat_28, C_TEXT, "--");
  sAlign(*pct, LV_ALIGN_TOP_RIGHT, -12, 6);
  *b = bar(c, 12, 33, LW - 40, 9);
  *reset = text(c, 12, 50, &lv_font_montserrat_16, C_MUTED, "Waiting for Claude Code");
}

static int ribbonW() { return tall() ? 208 : 328; }

// Today as a strip: Claude working, waiting for you, or neither.
static const int SLOTS = 144;
static String dayStrip;
static int daySlot = -1;
static lv_obj_t *ribbon, *workedLabel, *waitedLabel;

static void drawRibbon(lv_event_t *e) {
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target(e), &a);
  lv_draw_rect_dsc_t paint;
  lv_draw_rect_dsc_init(&paint);
  auto fill = [&](int from, int to, lv_color_t colour) {
    const int wide = lv_area_get_width(&a), units = ribbonW();  // the strip is counted in logical units
    lv_area_t r = {(lv_coord_t)(a.x1 + from * wide / units), a.y1, (lv_coord_t)(a.x1 + to * wide / units - 1), a.y2};
    paint.bg_color = colour;
    lv_draw_rect(ctx, &paint, &r);
  };
  for (int i = 0, j; i < (int)dayStrip.length() && i < SLOTS; i = j) {
    for (j = i + 1; j < (int)dayStrip.length() && j < SLOTS && dayStrip[j] == dayStrip[i]; j++) {}
    if (dayStrip[i] != '.') fill(i * ribbonW() / SLOTS, j * ribbonW() / SLOTS, dayStrip[i] == 'w' ? C_CLAY : C_YELLOW);
  }
  for (int hour = 6; hour < 24; hour += 6) fill(hour * ribbonW() / 24, hour * ribbonW() / 24 + 1, C_MUTED);
  if (daySlot >= 0) fill(daySlot * ribbonW() / SLOTS, daySlot * ribbonW() / SLOTS + 2, C_TEXT);  // now
}

// The two totals share a line, or take one each on the narrow screen.
static void placeWaited() {
  if (tall()) sAlign(waitedLabel, LV_ALIGN_TOP_LEFT, 12, 86);
  else sAlign(waitedLabel, LV_ALIGN_TOP_RIGHT, -12, 70);
}

static void buildToday(lv_obj_t *v) {
  lv_obj_t *c = card(v, 8, 208, LW - 16, tall() ? 108 : 92);
  text(c, 12, 8, &lv_font_montserrat_16, C_MUTED, "Today");
  ribbon = box(c, 8, 28, ribbonW(), 22, C_TRACK, 0);
  lv_obj_add_event_cb(ribbon, drawRibbon, LV_EVENT_DRAW_MAIN_END, NULL);
  const char *hours[] = {"6h", "12h", "18h"};
  for (int i = 0; i < 3; i++) text(c, 8 + (i + 1) * ribbonW() / 4 - (i ? 9 : 6), 52, &lv_font_montserrat_14, C_MUTED, hours[i]);
  workedLabel = text(c, 12, 70, &lv_font_montserrat_16, C_CLAY, "Claude --");
  waitedLabel = text(c, 0, 0, &lv_font_montserrat_16, C_YELLOW, "Your turn --");
  placeWaited();
}

static String duration(long secs);

static void buildStats(lv_obj_t *v) {
  lv_obj_add_flag(v, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(v, LV_DIR_VER);
  lv_obj_set_style_width(v, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(v, C_MUTED, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(v, LV_OPA_50, LV_PART_SCROLLBAR);
  window(v, 8, "Session", &sPct, &sBar, &sReset);
  sAge = text(lv_obj_get_parent(sReset), 0, 0, &lv_font_montserrat_14, C_MUTED);
  sAlign(sAge, tall() ? LV_ALIGN_TOP_MID : LV_ALIGN_BOTTOM_RIGHT, tall() ? 0 : -12, tall() ? 13 : -7);
  window(v, 84, "Week", &wPct, &wBar, &wReset);
  const char *names[] = {"Level", "Tasks", "Tools", "Yes / no"};
  const int tw = tall() ? 53 : 83;
  for (int i = 0; i < 4; i++) {
    lv_obj_t *c = card(v, 8 + i * (tw + 4), 160, tw, 40);
    lv_obj_t *n = text(c, 0, 5, &lv_font_montserrat_14, C_MUTED, names[i]);
    sWidth(n, tw);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    tile[i] = text(c, 0, 20, &lv_font_montserrat_18, C_TEXT);
    sWidth(tile[i], tw);
    lv_obj_set_style_text_align(tile[i], LV_TEXT_ALIGN_CENTER, 0);
  }
  buildToday(v);
  lv_obj_t *c = card(v, 8, tall() ? 324 : 308, LW - 16, tall() ? 150 : 132);
  text(c, 12, 10, &lv_font_montserrat_16, C_MUTED, "Latest terminal session");
  modelLabel = text(c, 12, 28, &lv_font_montserrat_20, C_TEXT, "--");
  text(c, 12, 56, &lv_font_montserrat_16, C_MUTED, "Context used");
  ctxPct = text(c, 0, 0, &lv_font_montserrat_16, C_TEXT, "--");
  sAlign(ctxPct, LV_ALIGN_TOP_RIGHT, -12, 56);
  ctxBar = bar(c, 12, 73, LW - 40, 7);
  costLabel = text(c, 12, 90, &lv_font_montserrat_16, C_TEXT);
  timeLabel = text(c, tall() ? 12 : 180, tall() ? 107 : 90, &lv_font_montserrat_16, C_TEXT);
  linesLabel = text(c, 12, tall() ? 124 : 109, &lv_font_montserrat_16, C_TEXT);
  box(v, 0, tall() ? 474 : 440, 1, 8, C_BG, 0);  // a little room under the last card
}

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
    const uint32_t wide = lv_obj_get_width(allowBtn);
    lv_obj_set_width(allowFill, min<uint32_t>(wide, held * wide / 1200));
    if (held >= 1200) answer("allow");
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    allowHeld = 0;
    sWidth(allowFill, 0);
  }
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t colour, lv_event_cb_t cb, lv_event_code_t code) {
  lv_obj_t *b = box(parent, x, y, w, h, colour, 14);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(b, LV_OBJ_FLAG_PRESS_LOCK);  // sliding off cancels
  lv_obj_add_event_cb(b, cb, code, NULL);
  return b;
}

static void buildQuestion(lv_obj_t *scr) {
  ask = box(scr, 0, 0, LW, LH, C_BG, 0);
  lv_obj_add_flag(ask, LV_OBJ_FLAG_CLICKABLE);
  askCount = box(ask, 0, 0, LW, 4, C_YELLOW, 0);
  lv_obj_t *dot = box(ask, 10, 15, 22, 22, C_YELLOW, 11);
  lv_obj_center(text(dot, 0, 0, &lv_font_montserrat_20, C_BG, "?"));
  askTool = text(ask, 40, 17, &lv_font_montserrat_20, C_TEXT);
  askBox = box(ask, 8, 44, LW - 16, LH - 138, C_CARD, 10);
  askText = text(askBox, 8, 6, &lv_font_montserrat_16, C_TEXT);
  sWidth(askText, LW - 32);
  lv_label_set_long_mode(askText, LV_LABEL_LONG_WRAP);
  lv_obj_t *pc = button(ask, 8, LH - 91, LW - 16, tall() ? 28 : 26, C_BG, onToPc, LV_EVENT_CLICKED);
  askHint = text(pc, 0, 0, &lv_font_montserrat_16, C_MUTED);
  if (tall()) {  // two lines
    sWidth(askHint, LW - 24);
    lv_obj_set_style_text_align(askHint, LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_obj_center(askHint);
  lv_obj_t *deny = button(ask, 8, LH - 62, tall() ? 72 : 96, 54, lv_color_hex(0x3A1F25), onDeny, LV_EVENT_CLICKED);
  lv_obj_center(text(deny, 0, 0, &lv_font_montserrat_20, C_RED, "Deny"));
  allowBtn = button(ask, tall() ? 88 : 112, LH - 62, tall() ? 144 : LW - 120, 54, lv_color_hex(0x163524), onAllow, LV_EVENT_ALL);
  lv_obj_set_style_clip_corner(allowBtn, true, 0);
  allowFill = box(allowBtn, 0, 0, 0, 54, lv_color_hex(0x24663E), 0);
  allowLabel = text(allowBtn, 0, 0, &lv_font_montserrat_20, C_TEXT, "Hold to allow");
  lv_obj_center(allowLabel);
  show(ask, false);
}

static lv_obj_t *moreMenu, *moreBle, *bleState, *bleCount, *bleHelp, *blePasskey, *bleForgetFill;
static uint32_t forgetHeld = 0;

// The screensaver: every scene in turn, or the one you keep. The zen garden comes after the scenes.
static const int ZEN = SCENE_COUNT, SAVER_ITEMS = SCENE_COUNT + 1;
static int saverChoice = -1;  // -1: all the scenes in turn
static int sceneNow = 0;
static uint32_t sceneStart = 0, saverDrawn = 0;

static void showScene(int next) {
  sceneNow = next;
  sceneStart = millis();
  directDirty = true;
}

static void showMore(int next) {
  if (next == MORE_SCENES && more != MORE_SCENES) showScene(saverChoice >= 0 ? saverChoice : 0);
  if (next == MORE_MENU && more != MORE_MENU) lv_obj_scroll_to_y(moreMenu, 0, LV_ANIM_OFF);
  more = next;
  directDirty = true;
  show(views[PG_SAVER], page == PG_SAVER && more != MORE_SCENES);
  show(moreMenu, more == MORE_MENU);
  show(moreBle, more == MORE_BLE);
  if (more != MORE_BLE) pairingUntil = 0;  // leaving closes the pairing window
  bleChanged = true;
}

static void onMore(lv_event_t *e) { showMore((int)(intptr_t)lv_event_get_user_data(e)); }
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
    const uint32_t wide = lv_obj_get_width(lv_obj_get_parent(bleForgetFill));
    lv_obj_set_width(bleForgetFill, min<uint32_t>(wide, held * wide / 1500));
    if (held >= 1500) {
      forgetHeld = 0;
      sWidth(bleForgetFill, 0);
      bleForget();
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    forgetHeld = 0;
    sWidth(bleForgetFill, 0);
  }
}

// The name of a menu row that has nothing written under it.
static void rowTitle(lv_obj_t *c, const char *name) {
  sAlign(text(c, 0, 0, tall() ? &lv_font_montserrat_18 : &lv_font_montserrat_20, C_TEXT, name), LV_ALIGN_LEFT_MID, 14, 0);
}

static void entry(lv_obj_t *parent, int y, const char *name, int target) {
  lv_obj_t *c = card(parent, 8, y, LW - 16, 46);
  lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(c, onMore, LV_EVENT_CLICKED, (void *)(intptr_t)target);
  rowTitle(c, name);
  sAlign(text(c, 0, 0, &lv_font_montserrat_20, C_CLAY, LV_SYMBOL_RIGHT), LV_ALIGN_RIGHT_MID, -14, 0);
}

// The four ways up: 1 and 3 are wide, 0 and 2 upright. (Also the BOOT button's job.)
static void setLayout(uint8_t way) {
  W = way & 1 ? 480 : 320;
  H = way & 1 ? 320 : 480;
  VIEW_H = H - TABS_H;
}
static void relayout();  // build the pages again for the new shape
static bool turnAsked = false;  // not from inside the row's own event: the row is about to be rebuilt
static void onTurnScreen(lv_event_t *) { turnAsked = true; }
static void applyRotation(uint8_t next) {
  bool reshaped = (next ^ rotation) & 1;
  if (reshaped) {
    zenFree();  // saves the sand's plan under the shape it was made for
    zen.planned = false;
    setLayout(next);
  }
  rotation = next;
  prefs.putUChar("rot", rotation);
  lcd.setRotation(rotation);
  if (reshaped) relayout();
  lv_obj_invalidate(lv_scr_act());
  directDirty = true;
}
static lv_obj_t *levelButton[3], *levelName[3];
static void markLevel() {
  for (int i = 0; i < 3; i++) {
    lv_obj_set_style_bg_color(levelButton[i], i == level ? C_CLAY : C_TRACK, 0);
    lv_obj_set_style_text_color(levelName[i], i == level ? C_BG : C_TEXT, 0);
  }
}
static void onLevel(lv_event_t *e) {
  level = (int)(intptr_t)lv_event_get_user_data(e);
  prefs.putUChar("level", level);
  markLevel();
}

static lv_obj_t *volumeButton[3], *volumeName[3];
static void markVolume() {
  for (int i = 0; i < 3; i++) {
    lv_obj_set_style_bg_color(volumeButton[i], i == volume ? C_CLAY : C_TRACK, 0);
    lv_obj_set_style_text_color(volumeName[i], i == volume ? C_BG : C_TEXT, 0);
  }
}
static void onVolume(lv_event_t *e) {
  volume = (int)(intptr_t)lv_event_get_user_data(e);
  prefs.putUChar("vol", volume);
  markVolume();
  play(SND_DONE);  // so that you hear what you chose
}

static void buildMore(lv_obj_t *v) {
  moreMenu = box(v, 0, 0, LW, LV, C_BG, 0);
  // More than fits: the menu scrolls, like Stats.
  lv_obj_add_flag(moreMenu, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(moreMenu, LV_DIR_VER);
  lv_obj_set_style_width(moreMenu, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(moreMenu, C_MUTED, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(moreMenu, LV_OPA_50, LV_PART_SCROLLBAR);
  entry(moreMenu, 5, "Screensaver", MORE_SCENES);
  entry(moreMenu, 55, "Bluetooth", MORE_BLE);
  lv_obj_t *shine = card(moreMenu, 8, 105, LW - 16, 46);
  if (tall()) rowTitle(shine, "Brightness");
  else {
    text(shine, 14, 6, &lv_font_montserrat_20, C_TEXT, "Brightness");
    text(shine, 14, 27, &lv_font_montserrat_16, C_MUTED, "Dimmer at night");
  }
  const char *names[] = {"Low", "Mid", "High"};
  for (int i = 0; i < 3; i++) {
    levelButton[i] = button(shine, tall() ? 114 + i * 35 : 180 + i * 54, 7, tall() ? 33 : 50, 32, C_TRACK, onLevel, LV_EVENT_CLICKED);
    lv_obj_set_style_radius(levelButton[i], 9, 0);
    lv_obj_remove_event_cb(levelButton[i], onLevel);
    lv_obj_add_event_cb(levelButton[i], onLevel, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    levelName[i] = text(levelButton[i], 0, 0, &lv_font_montserrat_16, C_TEXT, names[i]);
    lv_obj_center(levelName[i]);
  }
  markLevel();

  lv_obj_t *sound = card(moreMenu, 8, 155, LW - 16, 46);
  if (tall()) rowTitle(sound, "Sound");
  else {
    text(sound, 14, 6, &lv_font_montserrat_20, C_TEXT, "Sound");
    text(sound, 14, 27, &lv_font_montserrat_16, C_MUTED, "Questions, results");
  }
  const char *loud[] = {"Off", "Low", "High"};
  for (int i = 0; i < 3; i++) {
    volumeButton[i] = button(sound, tall() ? 114 + i * 35 : 180 + i * 54, 7, tall() ? 33 : 50, 32, C_TRACK, onVolume, LV_EVENT_CLICKED);
    lv_obj_set_style_radius(volumeButton[i], S(9), 0);
    lv_obj_remove_event_cb(volumeButton[i], onVolume);
    lv_obj_add_event_cb(volumeButton[i], onVolume, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    volumeName[i] = text(volumeButton[i], 0, 0, &lv_font_montserrat_16, C_TEXT, loud[i]);
    lv_obj_center(volumeName[i]);
  }
  markVolume();

  lv_obj_t *flip = card(moreMenu, 8, 205, LW - 16, 46);
  rowTitle(flip, "Turn screen");
  lv_obj_add_flag(flip, LV_OBJ_FLAG_CLICKABLE);  // each tap: a quarter turn further
  lv_obj_add_event_cb(flip, onTurnScreen, LV_EVENT_CLICKED, NULL);
  sAlign(text(flip, 0, 0, &lv_font_montserrat_20, C_CLAY, LV_SYMBOL_REFRESH), LV_ALIGN_RIGHT_MID, -14, 0);
  buildBattery(255);

  moreBle = box(v, 0, 0, LW, LV, C_BG, 0);
  lv_obj_t *back = button(moreBle, 8, 6, 64, 28, C_CARD, onMore, LV_EVENT_CLICKED);
  lv_obj_center(text(back, 0, 0, &lv_font_montserrat_16, C_TEXT, LV_SYMBOL_LEFT " Back"));
  text(moreBle, 84, 11, &lv_font_montserrat_20, C_TEXT, bleName);
  lv_obj_t *c = card(moreBle, 8, 40, LW - 16, tall() ? 144 : 108);
  bleState = text(c, 12, 10, &lv_font_montserrat_18, C_TEXT);
  bleCount = text(c, 12, 32, &lv_font_montserrat_16, C_MUTED);
  bleHelp = text(c, 12, 54, &lv_font_montserrat_16, C_MUTED);
  sWidth(bleHelp, LW - 38);
  lv_label_set_long_mode(bleHelp, LV_LABEL_LONG_WRAP);
  blePasskey = text(c, 12, tall() ? 104 : 74, &lv_font_montserrat_32, C_YELLOW);
  lv_obj_t *pair = button(moreBle, 8, tall() ? 190 : 154, tall() ? 224 : 168, 44, C_CLAY, onPair, LV_EVENT_CLICKED);
  lv_obj_center(text(pair, 0, 0, &lv_font_montserrat_18, C_BG, "Start Pairing"));
  lv_obj_t *forget = button(moreBle, tall() ? 8 : 184, tall() ? 236 : 154, tall() ? 224 : 168, 44, lv_color_hex(0x3A1F25), onForget, LV_EVENT_ALL);
  lv_obj_set_style_clip_corner(forget, true, 0);
  bleForgetFill = box(forget, 0, 0, 0, 44, lv_color_hex(0x6A2A36), 0);
  lv_obj_center(text(forget, 0, 0, &lv_font_montserrat_18, C_RED, "Hold to forget"));
  show(moreBle, false);
}

static void updateBle() {
  put(bleState, bleSecure ? "Connected" : passkey ? "Pairing code"
                : pairingOpen() ? "Ready to pair" : "Not connected");
  int bonds = NimBLEDevice::getNumBonds();
  put(bleCount, "Paired computers: " + String(bonds));
  char code[16] = "";
  if (passkey) snprintf(code, sizeof(code), "%03lu %03lu", (unsigned long)(passkey / 1000), (unsigned long)(passkey % 1000));
  put(blePasskey, code);
  put(bleHelp, passkey ? String("")
               : pairingOpen() ? "On the computer: Bluetooth settings, Add device, " + String(bleName) + ". " +
                                     String((pairingUntil - millis()) / 1000) + " s left."
                               : String("Start pairing to connect."));
}

// The jar: notes from Claude, newest first. The computer keeps them; the screen asks when it lacks one.
static const int MAX_NOTES = 12;
static struct {
  String label, text;
} notes[MAX_NOTES];
static uint32_t jarHave = 0, jarNewest = 0, jarSeen = 0;
static bool reading = false;  // the reader covers the garden
static int noteAt = 0;
static lv_obj_t *noteLabel, *noteText, *noteCount, *newerBtn, *olderBtn, *jarDot;

static void showNote() {
  noteAt = constrain(noteAt, 0, max(0, jarCount - 1));
  put(noteLabel, notes[noteAt].label);
  put(noteText, notes[noteAt].text);
  put(noteCount, String(noteAt + 1) + " of " + String(jarCount));
  sAlign(noteCount, LV_ALIGN_TOP_RIGHT, -12, 14);
  lv_obj_set_style_opa(newerBtn, noteAt > 0 ? LV_OPA_COVER : LV_OPA_40, 0);
  lv_obj_set_style_opa(olderBtn, noteAt < jarCount - 1 ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void markJar() {
  jarNew = jarCount && jarNewest > jarSeen;
  show(jarDot, jarNew);
}

static void openJar(bool open) {
  reading = open && jarCount;
  directDirty = true;
  show(views[PG_GARDEN], page == PG_GARDEN && reading);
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

static lv_obj_t *noteButton(lv_obj_t *v, int x, const char *name, int step) {
  lv_obj_t *b = box(v, x, LV - 40, (LW - 24) / 2, 36, C_CARD, 12);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(b, onNote, LV_EVENT_CLICKED, (void *)(intptr_t)step);
  lv_obj_center(text(b, 0, 0, &lv_font_montserrat_18, C_TEXT, name));
  return b;
}

static void buildJar(lv_obj_t *v) {
  lv_obj_t *back = button(v, 8, 6, 64, 28, C_CARD, onJarBack, LV_EVENT_CLICKED);
  lv_obj_center(text(back, 0, 0, &lv_font_montserrat_16, C_TEXT, LV_SYMBOL_LEFT " Back"));
  text(v, 84, 11, &lv_font_montserrat_20, C_TEXT, "From Claude");
  noteCount = text(v, 0, 0, &lv_font_montserrat_16, C_MUTED);
  lv_obj_t *c = card(v, 8, 40, LW - 16, LV - 86);
  noteLabel = text(c, 12, 10, &lv_font_montserrat_16, C_MUTED);
  noteText = text(c, 12, 32, &lv_font_montserrat_18, C_TEXT);
  sWidth(noteText, LW - 40);
  lv_label_set_long_mode(noteText, LV_LABEL_LONG_WRAP);
  newerBtn = noteButton(v, 8, LV_SYMBOL_LEFT " Newer", -1);
  olderBtn = noteButton(v, LW / 2 + 4, "Older " LV_SYMBOL_RIGHT, 1);
}

// While you were away: kept until the first touch, built only while it is on screen.
static struct {
  uint32_t number = 0, seen = 0;
  int minutes = 0, tasks = 0, before = -1, now = -1;
  String projects, waiting;
} recap;

static lv_obj_t *recapBox = NULL;
static bool recapDue() { return !recapBox && recap.number && recap.number != recap.seen; }
// Something lies over the pages: no painting on top of it, and no touch for what is underneath.
static bool covered() { return q.active || flashUntil || recapBox || lowBox; }

static void closeRecap() {
  if (!recapBox) return;
  lv_obj_del_async(recapBox);
  recapBox = NULL;
  directDirty = true;
}
static void onRecap(lv_event_t *) { closeRecap(); }

static void centred(lv_obj_t *parent, int y, int w, const lv_font_t *font, lv_color_t colour, const String &s) {
  lv_obj_t *l = text(parent, 0, y, font, colour, s.c_str());
  sSize(l, w, lv_font_get_line_height(font));
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}

static void openRecap() {
  recap.seen = recap.number;
  tell("W!");
  recapBox = box(lv_scr_act(), 0, 0, LW, LH, C_BG, 0);
  lv_obj_move_to_index(recapBox, lv_obj_get_index(ask));  // under a question and the answer's flash
  lv_obj_add_flag(recapBox, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(recapBox, onRecap, LV_EVENT_CLICKED, NULL);
  centred(recapBox, 18, LW, &lv_font_montserrat_28, C_CLAY, "While you were away");
  centred(recapBox, 46, LW, &lv_font_montserrat_16, C_MUTED, duration(recap.minutes * 60L));
  lv_obj_t *c = card(recapBox, 8, tall() ? 100 : 70, LW - 16, 134);
  centred(c, 14, LW - 16, &lv_font_montserrat_28, C_TEXT,
          recap.tasks == 1 ? String("1 task finished")
          : recap.tasks    ? String(recap.tasks) + " tasks finished"
                           : String("No task finished"));
  centred(c, 40, LW - 16, &lv_font_montserrat_16, C_MUTED, recap.projects);
  centred(c, 70, LW - 16, &lv_font_montserrat_18, recap.waiting.length() ? C_YELLOW : C_GREEN,
          recap.waiting.length() ? "Needs you: " + recap.waiting : String("Nothing is waiting for you"));
  String limit = "Session limit ";
  if (recap.before >= 0 && recap.before != recap.now) limit += String(recap.before) + "% " LV_SYMBOL_RIGHT " ";
  if (recap.now >= 0) centred(c, 102, LW - 16, &lv_font_montserrat_18, C_TEXT, limit + String(recap.now) + "%");
  centred(recapBox, LH - 25, LW, &lv_font_montserrat_16, C_MUTED, "Tap to close");
  directDirty = true;
}

static lv_obj_t *batPct, *batSub, *ecoSwitch, *offName, *offHint;
static bool batSaver = false;  // eco mode: on battery and idle, the screen goes off
static uint32_t ECO_AFTER = 60000, offArmedAt = 0;  // ECO changes the first for tests
static uint32_t lowAt = 0, lowShownAt = 0;

static void powerOff() {
  lcd.setBrightness(0);
  lcd.sleep();
  i2s_driver_uninstall(I2S_NUM_0);
  NimBLEDevice::deinit(true);
  boardPowerDown();
}

static void onBattery(lv_event_t *) {
  if (batPlugged() && bat.pct >= 0) batFull();
}
static void onEco(lv_event_t *) {
  batSaver = lv_obj_has_state(ecoSwitch, LV_STATE_CHECKED);
  prefs.putBool("batsave", batSaver);
}
static void onPowerOff(lv_event_t *) {
  if (offArmedAt && millis() - offArmedAt < 4000) powerOff();
  offArmedAt = millis() | 1;
}

static lv_obj_t *powerRow(int y, const char *name, const char *what, lv_event_cb_t cb, lv_obj_t **sub) {
  lv_obj_t *c = card(moreMenu, 8, y, LW - 16, 46);
  if (cb) {
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, cb, LV_EVENT_CLICKED, NULL);
  }
  text(c, 14, 6, &lv_font_montserrat_20, C_TEXT, name);
  lv_obj_t *l = text(c, 14, 27, &lv_font_montserrat_16, cb == onPowerOff ? C_RED : C_MUTED, what);
  if (sub) *sub = l;
  return c;
}

static void buildBattery(int y) {
  lv_obj_t *c = powerRow(y, "Battery", "", onBattery, &batSub);
  batPct = text(c, 0, 0, &lv_font_montserrat_28, C_TEXT, "--");
  sAlign(batPct, LV_ALIGN_TOP_RIGHT, -12, 5);
  lv_obj_t *ecoWhat;
  lv_obj_t *eco = powerRow(y + 50, "Eco mode", "On battery: screen off when idle", NULL, &ecoWhat);
  const int extra = tall() ? 14 : 0;  // the line under the name takes two there
  if (tall()) {
    sHeight(eco, 60);
    sWidth(ecoWhat, 136);
    lv_label_set_long_mode(ecoWhat, LV_LABEL_LONG_WRAP);
  }
  ecoSwitch = lv_switch_create(eco);
  sSize(ecoSwitch, 56, 30);
  sAlign(ecoSwitch, LV_ALIGN_RIGHT_MID, -12, 0);
  sClick(ecoSwitch, 10);
  lv_obj_set_style_bg_color(ecoSwitch, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_bg_color(ecoSwitch, C_CLAY, LV_PART_INDICATOR | LV_STATE_CHECKED);
  if (batSaver) lv_obj_add_state(ecoSwitch, LV_STATE_CHECKED);
  lv_obj_add_event_cb(ecoSwitch, onEco, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_t *off = powerRow(y + 100 + extra, "Power off", "", onPowerOff, &offHint);
  offName = lv_obj_get_child(off, 0);
  sY(offName, 14);  // in the middle: the line under it only appears after a first tap
  box(moreMenu, 0, y + 150 + extra, 1, 6, C_BG, 0);
}

static void updateBattery() {
  lv_color_t colour = batPlugged() ? C_YELLOW : bat.pct < 20 ? C_RED : C_MUTED;
  show(batLabel, bat.pct >= 0);
  if (bat.pct >= 0) {
    put(batLabel, String(LV_SYMBOL_CHARGE) + " " + String(bat.pct) + "%");
    setColourIf(batLabel, LV_STYLE_TEXT_COLOR, colour);
  }
  if (page != PG_SAVER || more != MORE_MENU) return;
  put(batPct, bat.pct >= 0 ? String(bat.pct) + "%" : String("--"));
  sAlign(batPct, LV_ALIGN_TOP_RIGHT, -12, 5);
  put(batSub, batLine());
  bool armed = offArmedAt && millis() - offArmedAt < 4000;
  sY(offName, armed ? 6 : 14);
  put(offHint, armed ? "Tap again to switch off" : "");
}

static void closeLow() {
  if (!lowBox) return;
  lv_obj_del_async(lowBox);
  lowBox = NULL;
  directDirty = true;
}
static void onLow(lv_event_t *) { closeLow(); }

// At 10% or less, on the battery: say so now, then every two minutes until it is charged.
static void checkLow(uint32_t now) {
  bool low = bat.pct >= 0 && bat.pct <= 10 && !batPlugged();
  if (lowBox && (!low || now - lowShownAt > 8000)) closeLow();
  else if (!lowBox && low && !q.active && !passkey && (!lowAt || now - lowAt > 120000)) {
    lowAt = lowShownAt = now;
    play(SND_OOPS);
    lowBox = box(lv_scr_act(), 0, 0, LW, LH, C_BG, 0);
    lv_obj_move_to_index(lowBox, lv_obj_get_index(ask));
    lv_obj_add_flag(lowBox, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(lowBox, onLow, LV_EVENT_CLICKED, NULL);
    box(lowBox, 0, 0, LW, 6, C_RED, 0);
    centred(lowBox, 46, LW, &lv_font_montserrat_32, C_RED, LV_SYMBOL_CHARGE);
    centred(lowBox, 90, LW, &lv_font_montserrat_32, C_RED, "Low battery");
    centred(lowBox, 136, LW, &lv_font_montserrat_20, C_TEXT, "Please charge");
    directDirty = true;
  }
}

// Power key, low battery and eco mode, once per turn of the loop.
static void handlePower() {
  uint32_t now = millis();
  batSample();
  static uint32_t last = 0;
  if (now - last >= 200) {
    last = now;
    checkLow(now);
    updateBattery();
  }
  // Eco mode: unplugged and idle for a minute, the screen goes off and the processor slows down. Bluetooth still
  // listens, and anything from Claude, a touch, a button or a cable wakes it.
  bool want = batSaver && !batPlugged() && bat.pct >= 0 && !q.active && !passkey && !lowBox && quiet(state) &&
              now - quietSince > ECO_AFTER;
  if (want != ecoSleep) {
    ecoSleep = want;
    setCpuFrequencyMhz(want ? 80 : 240);
    directDirty = true;
    lv_obj_invalidate(lv_scr_act());
  }
}

static void buildUi() {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C_BG, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < PAGE_COUNT; i++) {
    views[i] = box(scr, 0, 0, LW, LV, C_BG, 0);
    show(views[i], i == PG_STATUS);
  }
  buildStatus(views[PG_STATUS]);
  buildMonitor(views[PG_MONITOR]);
  buildStats(views[PG_STATS]);
  buildMore(views[PG_SAVER]);
  buildJar(views[PG_GARDEN]);

  tabBar = box(scr, 0, LV, LW, 36, C_BAR, 0);
  for (int i = 0; i < PAGE_COUNT; i++) {
    int p = TAB_PAGE[i];
    lv_obj_t *t = box(tabBar, tall() ? 1 + i * 48 : 3 + i * 71, 4, tall() ? 46 : 68, 28, C_CLAY, 9);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    sClick(t, 6);
    lv_obj_add_event_cb(t, onTab, LV_EVENT_CLICKED, (void *)(intptr_t)p);
    tabs[p] = t;
    tabLabels[p] = text(t, 0, 0, &lv_font_montserrat_16, C_MUTED, TAB_NAME[i]);
    lv_obj_center(tabLabels[p]);
  }
  jarDot = box(tabs[PG_GARDEN], tall() ? 39 : 60, 2, 6, 6, C_YELLOW, 3);
  show(jarDot, false);

  buildQuestion(scr);
  flashBox = box(scr, 0, 0, LW, LH, C_GREEN, 0);
  flashLabel = text(flashBox, 0, 0, &lv_font_montserrat_32, C_BG);
  show(flashBox, false);
}

static void markTab() {
  for (int i = 0; i < PAGE_COUNT; i++) {
    lv_obj_set_style_bg_opa(tabs[i], i == page ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(tabLabels[i], i == page ? C_BG : C_MUTED, 0);
  }
}

static void showMore(int next);

static void setPage(int next) {
  page = next;
  saverShowing = false;
  quietSince = millis();
  directDirty = true;
  if (page == PG_STATS) lv_obj_scroll_to_y(views[PG_STATS], 0, LV_ANIM_OFF);
  reading = false;
  stopReplay();
  for (int i = 0; i < PAGE_COUNT; i++) show(views[i], i == page && i != PG_GARDEN);
  showMore(MORE_MENU);
  markTab();
  tell(String("V\t") + PAGE_NAME[page]);
}

// ---------------------------------------------------------------- updates

static bool busy() { return !quiet(state) && state != "done" && state != "oops"; }

static lv_color_t stateColour(const String &s) {
  if (s == "done") return C_GREEN;
  if (s == "oops") return C_RED;
  if (quiet(s)) return C_BLUE;
  if (s == "ask") return C_YELLOW;
  return C_CLAY;
}
static lv_color_t accent() { return stateColour(state); }

// Fill the list from an A message: p[1..] are the rows.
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
    int r = rowCount++, indent = part[0] == "1" ? 14 : 0;
    sX(rowBox[r], indent);
    const int wide = tall() ? 218 : LW - 146;
    sWidth(rowBox[r], wide - indent);
    lv_obj_set_style_bg_color(rowDot[r], stateColour(part[1]), 0);
    sSize(rowName[r], wide - 56 - indent, 15);
    sSize(rowWhat[r], wide - 28 - indent, 13);
    put(rowName[r], part[2]);
    put(rowWhat[r], part[3]);
    rowInfo[r].state = part[1];
    rowInfo[r].secs = part[4].toInt();
    show(rowBox[r], true);
  }
  for (int r = rowCount; r < MAX_ROWS; r++) show(rowBox[r], false);
}

static void updateRows() {
  long since = (millis() - rowsAt) / 1000;
  for (int r = 0; r < rowCount; r++) {
    char t[16] = "";
    long s = rowInfo[r].secs + since;
    if (!quiet(rowInfo[r].state) && rowInfo[r].state != "done") snprintf(t, sizeof(t), "%ld:%02ld", s / 60, s % 60);
    put(rowTime[r], t);
    sAlign(rowTime[r], LV_ALIGN_TOP_RIGHT, -7, 5);
  }
}

static void drawCritter() {
  static const char *names[] = {"sleep", "idle", "think", "type", "read", "search", "run", "web", "agents", "ask", "done", "oops"};
  static const uint8_t durations[] = {30, 22, 18, 11, 20, 15, 9, 15, 15, 13, 10, 14};  // in 10 ms, 8 frames each
  int idx = 1;
  for (int i = 0; i < 12; i++)
    if (state == names[i]) idx = i;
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
    for (int n = mascotData[r]; n && at < 128 * 128; n--) critterBuf[at++] = colour;
  }
  lv_obj_invalidate(critter);
}

static void updateStatus() {
  drawCritter();
  show(stSingle, rowCount < 2);
  show(stList, rowCount >= 2);
  if (rowCount >= 2) updateRows();
  put(stTitle, title);
  setColourIf(stTitle, LV_STYLE_TEXT_COLOR, accent());
  String d = detail;
  d.replace('\x1f', '\n');
  put(stDetail, d);
  uint32_t secs = (millis() - stateSince) / 1000;
  char t[16] = "";
  if (state != "sleep") snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
  put(stTime, t);
  put(stSessions, sessions == 1 ? String("1 session") : String(sessions) + " sessions");
  for (int i = 0; i < 6; i++) show(stDots[i], i < sessions);
  bool stoppable = busy() && state != "ask";
  show(brakeBtn, stoppable);
  int running = 0;  // sessions at work: the brake stops all of them, and should say so
  for (int r = 0; r < rowCount; r++)
    if (lv_obj_get_x(rowBox[r]) == 0 && !quiet(rowInfo[r].state) && rowInfo[r].state != "done") running++;
  if (!brakePulled) {
    put(brakeLabel, running > 1 ? "Hold: stop all" : "Hold to stop");
    alignIf(brakeLabel, LV_ALIGN_CENTER, 0, 0);
  }
  if (!stoppable && (brakePulled || brakeHeld)) {
    brakePulled = false;
    brakeHeld = 0;
    sWidth(brakeFill, 0);
    put(brakeLabel, "Hold to stop");
  }
  show(stActivity, busy());
  if (busy()) {
    sX(stActivity, (int)(millis() / 5 % (LW + 60)) - 60);
    setColourIf(stActivity, LV_STYLE_BG_COLOR, accent());
  }
}

static String rate(long bytes) {
  if (bytes >= 1048576) return String(bytes / 1048576.0f, 1) + " MB/s";
  return String(bytes / 1024) + " KB/s";
}

static String gigabytes(long mb) {
  float gb = mb / 1024.0f;
  return String(gb, gb < 100 ? 1 : 0);
}

// Called once per message from the computer, so that the graphs advance with the data.
static void updateMonitor(long ramFree, long ramTotal, long diskFree, long diskTotal, int cpu, int gpu, int temp, long down, long up) {
  put(ramValue, gigabytes(ramFree));
  put(diskValue, gigabytes(diskFree));
  lv_arc_set_value(arcRam, ramTotal ? 100 - (int)(100LL * ramFree / ramTotal) : 0);  // arc = how full
  lv_arc_set_value(arcDisk, diskTotal ? 100 - (int)(100LL * diskFree / diskTotal) : 0);
  put(cpuLabel, "CPU " + String(cpu) + "%");
  put(gpuLabel, gpu >= 0 ? "GPU " + String(gpu) + "%  " + String(temp) + "\xC2\xB0""C" : String("GPU --"));
  put(downLabel, "Down " + rate(down));
  put(upLabel, "Up " + rate(up));
  lv_chart_set_next_value(cpuChart, cpuSeries, cpu);
  static long peak = 1;
  peak = max<long>(max<long>(peak - peak / 30, down / 1024), 64);
  lv_chart_set_range(netChart, LV_CHART_AXIS_PRIMARY_Y, 0, peak);
  lv_chart_set_next_value(netChart, netSeries, down / 1024);
}

static String duration(long secs) {
  long m = (secs + 59) / 60;
  if (m >= 60) return String(m / 60) + " h " + String(m % 60) + " min";
  return String(m) + " min";
}

static void setWindow(lv_obj_t *pct, lv_obj_t *b, int value) {
  put(pct, value < 0 ? String("--") : String(value) + "%");
  sAlign(pct, LV_ALIGN_TOP_RIGHT, -12, 6);
  lv_color_t colour = value >= 90 ? C_RED : value >= 75 ? C_YELLOW : C_CLAY;
  lv_bar_set_value(b, value < 0 ? 0 : value, LV_ANIM_OFF);
  setColourIf(b, LV_STYLE_BG_COLOR, colour, LV_PART_INDICATOR);
  setColourIf(pct, LV_STYLE_TEXT_COLOR, value >= 75 ? colour : C_TEXT);
}

static void updateStats() {
  long since = usage.at ? (millis() - usage.at) / 1000 : 0;
  long left = usage.sSecs >= 0 ? usage.sSecs - since : -1;
  setWindow(sPct, sBar, left == 0 || (usage.sSecs >= 0 && left < 0) ? -1 : usage.sPct);
  bool forecast = fullIn >= 0 && usage.sPct >= 0 && left > 0;
  put(sReset, usage.sPct < 0 || left <= 0 ? String("Waiting for Claude Code")
              : forecast ? "Full at " + fullAt + (tall() ? ", resets " : "  -  resets in ") + duration(left)
                         : "Resets in " + duration(left));
  setColourIf(sReset, LV_STYLE_TEXT_COLOR, forecast ? C_YELLOW : C_MUTED);
  long age = usage.age >= 0 ? usage.age + since : -1;
  put(sAge, age < 90 || forecast ? String("") : "as of " + duration(age) + " ago");
  sAlign(sAge, tall() ? LV_ALIGN_TOP_MID : LV_ALIGN_BOTTOM_RIGHT, tall() ? 0 : -12, tall() ? 13 : -7);
  setWindow(wPct, wBar, usage.wPct);
  put(wReset, usage.wPct < 0 ? String("Waiting for Claude Code") : "Resets " + usage.week);

  put(tile[0], String(1 + cDone / 10));
  put(tile[1], String(cDone));
  put(tile[2], String(cTools));
  put(tile[3], String(cAllow) + " / " + String(cDeny));

  put(modelLabel, usage.model.length() ? usage.model : String("--"));
  put(ctxPct, usage.ctx < 0 ? String("--") : String(usage.ctx) + "%");
  sAlign(ctxPct, LV_ALIGN_TOP_RIGHT, -12, 56);
  lv_bar_set_value(ctxBar, usage.ctx < 0 ? 0 : usage.ctx, LV_ANIM_OFF);
  setColourIf(ctxBar, LV_STYLE_BG_COLOR, usage.ctx >= 90 ? C_RED : usage.ctx >= 80 ? C_YELLOW : C_CLAY, LV_PART_INDICATOR);
  setColourIf(ctxPct, LV_STYLE_TEXT_COLOR, usage.ctx >= 90 ? C_RED : usage.ctx >= 80 ? C_YELLOW : C_TEXT);
  put(costLabel, "Cost estimate " + (usage.cost.length() ? "$" + usage.cost : String("--")));
  put(timeLabel, usage.minutes < 0 ? String("Open --") : "Open " + duration(usage.minutes * 60L));
  put(linesLabel, "Lines changed  +" + String(usage.added) + "  -" + String(usage.removed));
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
  play(SND_ASK);
  q.active = true;
  q.id = id;
  q.start = millis();
  q.timeout = seconds * 1000UL;
  allowHeld = 0;
  blockTouch = true;
  what.replace('\x1f', '\n');
  show(flashBox, false);
  flashUntil = 0;
  show(ask, true);
  put(askTool, tool);
  put(askText, what);
  lv_obj_update_layout(ask);
  // Never offer to approve something that is not entirely on screen.
  q.allowable = allowable && lv_obj_get_height(askText) <= lv_obj_get_height(askBox) - 10;
  put(askHint, q.allowable ? "Tap here to answer on the computer" : "Too long: tap here, answer on the computer");
  lv_obj_center(askHint);
  sWidth(allowFill, 0);
  lv_obj_set_style_bg_color(allowBtn, q.allowable ? lv_color_hex(0x163524) : C_CARD, 0);
  lv_obj_set_style_text_color(allowLabel, q.allowable ? C_TEXT : C_MUTED, 0);
  put(allowLabel, q.allowable ? "Hold to allow" : "On the computer");
  lv_obj_center(allowLabel);
}

// ---------------------------------------------------------------- drawing outside LVGL

// Screenshot rows, run-length encoded: "R x y w h" then one "count:rgb565,..." line per row.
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

static const int BAND = 34;
static lv_disp_drv_t display;
static lv_disp_t *disp;
static LGFX_Sprite band(&lcd);

// A band of a picture, cut at the tabs.
static void pushBand(int top) {
  if (shooting) {
    dumpRect(0, top, W, min(BAND, VIEW_H - top), (const uint16_t *)band.getBuffer());
    return;
  }
  lcd.setClipRect(0, 0, W, VIEW_H);
  band.pushSprite(0, top);
  lcd.clearClipRect();
  lcd.dirty = true;
}

static void paintGarden(const Garden &g, uint32_t date, int hour, uint32_t hold) {
  uint32_t now = millis();
  for (int top = 0; top < VIEW_H; top += BAND) {
    drawGarden(band, top, g, date, hour, hold, now);
    pushBand(top);
  }
}

// The time-lapse: a few seconds from planting to today, then back by itself.
static uint32_t replayAt = 0;
static Garden preview;                    // a pretend one for trying the replay; never saved
static const Garden *replayOf = &garden;
static uint32_t gardenHold = 0;  // how long the planting button has been held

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
    if (k <= total + 2500 / each) {  // the last day stays for a moment
      uint32_t date;
      Garden then = pastGarden(*replayOf, min(k, total), date);
      paintGarden(then, date, hourNow, 0);
      return;
    }
    stopReplay();
  }
  paintGarden(garden, today, hourNow, gardenHold);
}

// The screensaver scenes are drawn live. On its page a tap shows the next one, and the button keeps it.
static const uint32_t SAVER_AFTER = 30000, SCENE_TIME = 24000;
#define KEEP_X (W - S(142))
#define KEEP_Y (VIEW_H - S(34))
static const int KEEP_W = 178, KEEP_H = 37;

static bool choosing() { return page == PG_SAVER && more == MORE_SCENES; }

static void drawPill(LGFX_Sprite &s, int top, int x, int y, int w, const char *label, uint16_t back, uint16_t ink) {
  s.fillRoundRect(x, y - top, w, KEEP_H, KEEP_H / 2, back);
  s.setTextColor(ink);
  s.drawString(label, x + w / 2, y + KEEP_H / 2 - top);
}

static void drawKeep(LGFX_Sprite &s, int top, int scene) {
  bool kept = saverChoice == scene;
  uint16_t dark = s.color565(14, 17, 22), clay = s.color565(217, 119, 87);
  s.setFont(&fonts::DejaVu18);
  s.setTextDatum(middle_center);
  drawPill(s, top, KEEP_X, KEEP_Y, KEEP_W, kept ? "Selected" : "Select", kept ? clay : dark, kept ? dark : TFT_WHITE);
  s.setTextDatum(top_left);
}

static void paintScene(int scene, uint32_t ms) {
  if (scene == ZEN) {
    if (!zenReady()) {  // no memory for the sand: show a scene instead
      showScene(0);
      return;
    }
    zenTick();
  }
  for (int top = 0; top < VIEW_H; top += BAND) {
    if (scene == ZEN) drawZen(band, top);
    else drawScene(band, top, scene, ms);
    if (choosing()) drawKeep(band, top, scene);
    pushBand(top);
  }
}

static void paintSaver() {
  if (!choosing()) {
    if (saverChoice >= 0) {
      if (sceneNow != saverChoice) showScene(saverChoice);
    } else {
      // Move on after SCENE_TIME, or when the screensaver comes back after something else.
      bool back = saverDrawn && millis() - saverDrawn > 500;
      if (back || sceneNow == ZEN || millis() - sceneStart >= SCENE_TIME) showScene((sceneNow + 1) % SCENE_COUNT);
    }
  }
  paintScene(sceneNow, millis() - sceneStart);
  saverDrawn = millis();
}

static void tapScene(int x, int y) {
  if (x >= KEEP_X - S(8) && y >= KEEP_Y - S(8)) {
    saverChoice = saverChoice == sceneNow ? -1 : sceneNow;
    prefs.putChar("saver", saverChoice);
  } else {
    showScene((sceneNow + 1) % SAVER_ITEMS);
  }
}

// ---------------------------------------------------------------- touch

static struct {
  bool down = false;
  int x = 0, y = 0, startX = 0, startY = 0;
  uint32_t since = 0;
} finger;
static bool planting = false;

static bool onPlantButton(int x, int y) {
  return x >= PLANT_X - S(6) && x < PLANT_X + PLANT_W + S(6) && y >= PLANT_Y - S(8) && y < PLANT_Y + PLANT_H + S(8);
}

static void touchStep(bool touched, int x, int y) {
  static int hits = 0, misses = 0;
  if (touched) {
    x = constrain(x, 0, 479);  // the board answers for the landscape screen the right way up
    y = constrain(y, 0, 319);
    const int lx = x, ly = y;
    if (rotation == 3) x = 479 - lx, y = 319 - ly;
    else if (rotation == 0) x = 319 - ly, y = lx;
    else if (rotation == 2) x = ly, y = 479 - lx;
    misses = 0;
    finger.x = x;
    finger.y = y;
    if (!finger.down && ++hits >= 2) {  // two readings in a row: a real touch
      finger.down = true;
      finger.startX = x;
      finger.startY = y;
      finger.since = millis();
      if (saverShowing) {  // the first touch only wakes the screen
        saverShowing = false;
        directDirty = true;
        blockTouch = true;
        lv_obj_invalidate(lv_scr_act());
        show(views[PG_STATUS], true);
      }
      quietSince = millis();
      if (ecoSleep) blockTouch = true;  // this touch only wakes the screen
      if (!blockTouch && recapDue() && !q.active && !flashUntil && !passkey) {  // this touch only opens the recap
        openRecap();
        blockTouch = true;
      }
      planting = !blockTouch && !covered() && page == PG_GARDEN && !reading && !garden.planted && today && onPlantButton(x, y);
    }
  } else {
    hits = 0;
    if (finger.down && ++misses >= 3) {
      finger.down = false;
      int dx = finger.x - finger.startX, dy = finger.y - finger.startY;
      if (!blockTouch && !covered() && abs(dx) > S(70) && abs(dx) > 2 * abs(dy)) {
        int tab = 0;
        for (int i = 0; i < PAGE_COUNT; i++)
          if (TAB_PAGE[i] == page) tab = i;
        setPage(TAB_PAGE[(tab + (dx < 0 ? 1 : PAGE_COUNT - 1)) % PAGE_COUNT]);
      }
      if (!blockTouch && !covered() && page == PG_SAVER && more == MORE_SCENES && abs(dx) < S(20) && abs(dy) < S(20) && finger.y < VIEW_H)
        tapScene(finger.x, finger.y);
      if (!blockTouch && !covered() && page == PG_GARDEN && !reading && abs(dx) < S(20) && abs(dy) < S(20) && finger.y < VIEW_H) {
        if (replayAt) stopReplay();  // any tap on the garden ends the replay
        else if (finger.x >= JAR_X - S(12) && finger.y >= JAR_Y - S(10)) openJar(true);
        else if (finger.x < S(140) && finger.y >= VIEW_H - S(44)) startReplay(garden);
      }
      blockTouch = false;
      planting = false;
    }
  }

  gardenHold = 0;
  if (planting && finger.down) {
    if (q.active || page != PG_GARDEN || !onPlantButton(finger.x, finger.y)) {
      planting = false;
    } else {
      gardenHold = millis() - finger.since;
      if (gardenHold >= PLANT_HOLD) {
        planting = false;
        gardenHold = 0;
        plantSeed();
      }
    }
  }
}

// The readings since the last turn of the loop. It stops where the finger lands or lifts, so that LVGL sees both.
static void pollTouch() {
  TouchSample sample;
  const bool was = finger.down;
  while (finger.down == was && xQueueReceive(touchQueue, &sample, 0)) touchStep(sample.down, sample.x, sample.y);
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
  lcd.dirty = true;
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

// Receive a file in 512-byte blocks, acknowledging each one with "K".
static void receiveFile(const String &name, long size) {
  bool kit = name.startsWith("kit/");
  if (!sdOk || size <= 0 || size > 8000000 || (!kit && name.indexOf('/') >= 0) || name.indexOf("..") >= 0) {
    Serial.println("ERR refused");
    return;
  }
  String path = (kit ? "/" : "/anim/") + name;
  for (int i = path.indexOf('/', 1); i > 0; i = path.indexOf('/', i + 1)) CARD.mkdir(path.substring(0, i));
  File f = CARD.open(path, FILE_WRITE);
  if (!f) {
    Serial.println("ERR open");
    return;
  }
  Serial.println("K");
  static uint8_t block[512];
  long left = size;
  while (left > 0) {
    size_t want = min<long>(left, sizeof(block));
    if (Serial.readBytes(block, want) != want || f.write(block, want) != want) {
      f.close();
      Serial.println("ERR transfer");
      return;
    }
    left -= want;
    Serial.println("K");
  }
  f.close();
  File check = CARD.open(path);
  bool complete = check && (long)check.size() == size;
  if (check) check.close();
  Serial.println(complete ? "OK" : "ERR size");
}

static void screenshot() {
  shooting = true;
  Serial.printf("SHOT %d %d\n", W, H);
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(NULL);
  if (!covered() && page == PG_GARDEN && !reading) paintNow();
  if (!covered() && ((page == PG_SAVER && more == MORE_SCENES) || saverShowing)) paintScene(sceneNow, millis() - sceneStart);
  shooting = false;
  directDirty = true;
  Serial.println("END");
}

static void tell(const String &line) {
  Serial.println(line);
  bleSend(line);
}


static String lastRows, lastDay, lastPc;  // the latest A, R and M lines

static void onHello(bool wireless) {
  lv_mem_monitor_t pool;
  lv_mem_monitor(&pool);
  char hello[160];
  snprintf(hello, sizeof(hello), "HELLO companion 1 %d %d up=%lus reset=%d board=" BOARD_ID " screen=%s heap=%u ui=%u", sdOk, SCENE_COUNT,
           (unsigned long)(millis() / 1000), (int)esp_reset_reason(), boardScreen(lcd),
           (unsigned)ESP.getFreeHeap(), (unsigned)pool.free_size);
  if (wireless) bleSend(hello);
  else Serial.println(hello);
}

static void onStatus(const String *p) {
  if (p[1] != state || p[2] != title || p[3] != detail) stateSince = millis();
  if (p[1] != state) {
    if (p[1] == "ask") play(SND_ASK);
    else if (p[1] == "done") play(SND_DONE);
    else if (p[1] == "oops") play(SND_OOPS);
  }
  // Whatever you are looking at stays, unless Claude needs you.
  if (p[1] != state && p[1] == "ask" && page != PG_STATUS) setPage(PG_STATUS);
  if (!quiet(state) && quiet(p[1])) quietSince = millis();
  state = p[1];
  title = p[2];
  detail = p[3];
  sessions = p[4].toInt();
}

static void onUsage(const String *p) {
  usage.sPct = p[1].toInt();
  usage.sSecs = p[2].toInt();
  usage.wPct = p[3].toInt();
  usage.week = p[4];
  usage.age = p[5].toInt();
  usage.model = p[6];
  usage.ctx = p[7].toInt();
  usage.cost = p[8];
  usage.added = p[9].toInt();
  usage.removed = p[10].toInt();
  usage.minutes = p[11].toInt();
  usage.at = millis();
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
  if (i == count - 1) {  // the last one: the jar is complete
    jarCount = count;
    jarHave = jarNewest = strtoul(p[3].c_str(), NULL, 10);
    markJar();
    directDirty = true;
    if (reading) openJar(true);
  }
}

static void onDayLine(const String *p, const String &line) {
  lastDay = line;
  int slot = p[4].toInt();
  if (p[3] != dayStrip || slot != daySlot) {
    dayStrip = p[3];
    daySlot = slot;
    lv_obj_invalidate(ribbon);
  }
  put(workedLabel, "Claude " + duration(p[1].toInt() * 60L));
  put(waitedLabel, "Your turn " + duration(p[2].toInt() * 60L));
  placeWaited();
}

static void onAwayLine(const String *p, int n) {
  recap.number = strtoul(p[1].c_str(), NULL, 10);
  if (n >= 8) {
    recap.minutes = p[2].toInt();
    recap.tasks = p[3].toInt();
    recap.projects = p[4];
    recap.waiting = p[5];
    recap.before = p[6].toInt();
    recap.now = p[7].toInt();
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
  Serial.println("END");
}

// one day of a pretend garden's replay (for screenshots), saves nothing
static void onLapse(const String *p) {
  Garden pretend;
  pretend.planted = strtoul(p[1].c_str(), NULL, 10);
  pretend.lastDay = strtoul(p[2].c_str(), NULL, 10);
  pretend.days = p[3].toInt();
  pretend.trees = p[4].toInt();
  uint32_t date, k = constrain(p[5].toInt(), 1, (long)max<uint32_t>(1, grownDays(pretend)));
  Garden then = pastGarden(pretend, k, date);
  shooting = replaying = true;
  Serial.printf("SHOT %d %d\n", W, VIEW_H);
  paintGarden(then, date, 12, 0);
  shooting = false;
  replaying = replayAt != 0;
  Serial.printf("DATE %lu\n", (unsigned long)date);
  Serial.println("END");
}

// BATSIM mv plugged (0 mv ends it), saves nothing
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

static void handleLine(const String &line, bool wireless) {
  String p[12];
  int n = split(line, p, 12);
  if (p[0] != "?" && p[0] != "AUTH") heardAt = millis();
  // Files, screenshots and the key are for the cable only.
  if (wireless && (p[0] == "KEY" || p[0] == "PUT" || p[0] == "SHOT" || p[0] == "PEEK" || p[0] == "SCENE" || p[0] == "LETTER" || p[0] == "LAPSE" || p[0] == "PLAY" || p[0] == "ZEN" || p[0] == "ZSHOW" || p[0] == "ROT" || p[0] == "TOUCH?" || p[0] == "BATSIM" || p[0] == "ECO" || p[0] == "BEEP"))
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
    onStatus(p);
  } else if (p[0] == "A") {
    lastRows = line;
    setRows(p, n);
  } else if (p[0] == "M") {
    lastPc = line;
    String m[10];
    if (split(line, m, 10) == 10) {
      updateMonitor(m[1].toInt(), m[2].toInt(), m[3].toInt(), m[4].toInt(), m[5].toInt(), m[6].toInt(), m[7].toInt(),
                    m[8].toInt(), m[9].toInt());
      pcAt = millis();
    }
  } else if (p[0] == "U" && n >= 12) {
    onUsage(p);
  } else if (p[0] == "F" && n >= 3) {
    fullAt = p[1];
    fullIn = p[2].toInt();
  } else if (p[0] == "J" && n >= 3) {
    onJarLine(p);
  } else if (p[0] == "N" && n >= 6) {
    onNoteLine(p);
  } else if (p[0] == "JAR") {  // open the reader (for screenshots)
    setPage(PG_GARDEN);
    openJar(true);
  } else if (p[0] == "R" && n >= 5) {
    onDayLine(p, line);
  } else if (p[0] == "SCROLL" && n >= 2) {  // move the Stats page (for screenshots)
    lv_obj_scroll_to_y(views[PG_STATS], p[1].toInt(), LV_ANIM_OFF);
  } else if (p[0] == "W" && n >= 2) {
    onAwayLine(p, n);
  } else if (p[0] == "TOUCH") {  // as if the screen had been touched (for screenshots)
    if (recapDue()) openRecap();
    else closeRecap();
  } else if (p[0] == "G" && n >= 4) {
    gardenDate(p[1].toInt(), p[2].toInt(), p[3] == "1");
  } else if (p[0] == "PEEK" && n >= 6) {
    onPeek(p);
  } else if (p[0] == "LAPSE" && n >= 6) {
    onLapse(p);
  } else if (p[0] == "PLAY" && n >= 2 && today) {  // replay a pretend young tree (to try it before yours has days)
    preview.days = constrain(p[1].toInt(), 2, 8);
    preview.planted = dateNumber(dayNumber(today) - preview.days + 1);
    preview.lastDay = today;
    setPage(PG_GARDEN);
    startReplay(preview);
  } else if (p[0] == "ZEN" && n >= 3) {  // for screenshots: ZEN seconds rocks. Replaces the saved garden.
    if (zenReady()) {
      zenPlan(p[2].toInt());
      for (long i = p[1].toInt() * 20L; i > 0; i--) zenStep(0.05f);
      zenSave();
    }
  } else if (p[0] == "ZSHOW") {  // open the zen garden's page, and say how far it is
    setPage(PG_SAVER);
    showMore(MORE_SCENES);
    sceneNow = ZEN;
    if (zenReady()) Serial.printf("ZEN phase=%d rocks=%d/%d stroke=%d/%d heap=%u\n", (int)zen.phase, zen.placed,
                                  zen.rockCount, zen.stroke, zen.strokeCount, (unsigned)ESP.getFreeHeap());
  } else if (p[0] == "MENU" && n >= 2) {  // scroll the More menu (for screenshots)
    lv_obj_scroll_to_y(moreMenu, p[1].toInt(), LV_ANIM_OFF);
  } else if (p[0] == "ROT" && n >= 2) {  // for tests
    applyRotation(p[1].toInt() & 3);
    Serial.printf("ROT %d\n", rotation);
  } else if (p[0] == "TOUCH?") {  // where the finger was last seen (for checking a new board)
    Serial.printf("TOUCH %d %d down=%d\n", finger.x, finger.y, finger.down);
  } else if (p[0] == "BAT?") {
    Serial.printf("BAT %d mV %d%% usb=%d charger=%d sim=%d\n", bat.mv, bat.pct, bat.usb, bat.charger, bat.simulated);
  } else if (p[0] == "BATSIM" && n >= 3) {
    onBatSim(p);
  } else if (p[0] == "ECO" && n >= 3) {  // for tests: ECO on seconds (not saved)
    batSaver = p[1].toInt();
    ECO_AFTER = p[2].toInt() * 1000UL;
  } else if (p[0] == "BEEP" && n >= 2) {  // for tests: play a signal
    play((Sound)constrain(p[1].toInt(), 0, SND_COUNT - 1));
  } else if (p[0] == "LETTER") {
    Serial.print(LETTER);
  } else if (p[0] == "PAGE?") {
    tell(String("V\t") + PAGE_NAME[page]);
  } else if (p[0] == "MORE" && n >= 2) {  // open a screen of the More tab (for screenshots)
    setPage(PG_SAVER);
    showMore(constrain(p[1].toInt(), 0, 2));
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
  } else if (p[0] == "PUT" && n >= 3) {
    receiveFile(p[1], p[2].toInt());
  } else if (p[0] == "SCENE" && n >= 3) {  // screenshot of a scene at a given tenth of a second
    shooting = true;
    Serial.printf("SHOT %d %d\n", W, VIEW_H);
    paintScene(constrain(p[1].toInt(), 0, SCENE_COUNT - 1), p[2].toInt() * 100UL);
    shooting = false;
    Serial.println("END");
  } else if (p[0] == "RELOAD") {
    Serial.printf("OK %d\n", SCENE_COUNT);
  } else if (p[0] == "SHOT") {
    screenshot();
  }
}

static void relayout() {
  band.deleteSprite();
  band.createSprite(W, BAND);
  display.hor_res = W;
  display.ver_res = H;
  lv_disp_drv_update(disp, &display);
  lv_obj_clean(lv_scr_act());
  recapBox = lowBox = NULL;
  const int was = more;
  const uint32_t open = pairingUntil, quietWas = quietSince, rowsWere = rowsAt, pcWas = pcAt, heardWas = heardAt;
  buildUi();
  setPage(page);
  if (page == PG_SAVER && was != MORE_MENU) showMore(was);
  pairingUntil = open;
  if (lastRows.length()) handleLine(lastRows, false);
  if (lastDay.length()) handleLine(lastDay, false);
  if (lastPc.length()) handleLine(lastPc, false);
  quietSince = quietWas;
  rowsAt = rowsWere;
  pcAt = pcWas;
  heardAt = heardWas;
  markJar();
  bleChanged = true;
}

static void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      handleLine(line, false);
      line = "";
    } else if (c != '\r' && line.length() < 700) {
      line += c;
    }
  }
}

static void handleBle() {
  static String line;
  if (bleDropped) {  // a half-received line or an open question must not survive the link
    bleDropped = false;
    line = "";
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
      handleLine(line, true);
      line = "";
    } else if (c != '\r' && line.length() < 700) {
      line += c;
    }
  }
}

// ---------------------------------------------------------------- main

static void mountSd() {
  sdOk = boardMountCard();
}

// The BOOT button (back of the board) turns the picture upside down.
static void handleBoot() {
  static bool last = false;
  static uint32_t changed = 0;
  bool down = digitalRead(BOOT_BUTTON) == LOW;
  if (down != last && millis() - changed > 50) {
    last = down;
    changed = millis();
    if (!down && ecoSleep) quietSince = millis();
    else if (!down) {
      applyRotation((rotation + 1) & 3);
    }
  }
}

void setup() {
  boardBegin();
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);
  Serial.setTimeout(2000);
  pinMode(BOOT_BUTTON, INPUT_PULLUP);
  prefs.begin("companion");
  rotation = prefs.getUChar("rot", 1) & 3;
  setLayout(rotation);
  lcd.start(rotation);
  touchBegin();
  touchStart(lcd);
  volume = min<int>(prefs.getUChar("vol", 1), 2);
  soundBegin();
  level = min<int>(prefs.getUChar("level", 2), 2);
  jarSeen = prefs.getUInt("jar", 0);
  saverChoice = constrain((int)prefs.getChar("saver", -1), -1, SAVER_ITEMS - 1);
  batSaver = prefs.getBool("batsave", false);
  batBegin();
  lcd.setBrightness(SCREEN_LEVEL[level]);
  band.setColorDepth(16);
  band.createSprite(W, BAND);

  lv_init();
  static lv_color_t draw[480 * 24];
  static lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer, draw, NULL, 480 * 24);
  lv_disp_drv_init(&display);
  display.hor_res = W;
  display.ver_res = H;
  display.flush_cb = flush;
  display.draw_buf = &buffer;
  disp = lv_disp_drv_register(&display);
  lv_theme_default_init(disp, C_CLAY, C_BLUE, true, &lv_font_montserrat_14);
  static lv_indev_drv_t input;
  lv_indev_drv_init(&input);
  input.type = LV_INDEV_TYPE_POINTER;
  input.read_cb = readTouch;
  lv_indev_drv_register(&input);
  bleNameSet();
  buildUi();
  markTab();

  mountSd();
  loadGarden();
  bleBegin();
  stateSince = millis();
}

static void checkLink(uint32_t now) {
  // The computer speaks every few seconds: silence means the screen is on its own.
  if (heardAt && now - heardAt > 15000) {
    heardAt = 0;
    state = "sleep";
    title = "zzz";
    detail = "No computer connected";
    sessions = rowCount = 0;
    fullIn = -1;
    stateSince = quietSince = now;
  }
}

static void raisePairingScreen() {
  // A pairing code must be seen: bring the Bluetooth screen up.
  if (passkey && !(page == PG_SAVER && more == MORE_BLE)) {
    uint32_t open = pairingUntil;
    setPage(PG_SAVER);
    pairingUntil = open;
    showMore(MORE_BLE);
    pairingUntil = open;
  }
}

static void updateIdleScenes(uint32_t now) {
  // After a quiet while the status page gives way to the scenes.
  bool idleScenes = page == PG_STATUS && !q.active && !flashUntil && quiet(state) && now - quietSince > SAVER_AFTER;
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
      lv_obj_set_width(askCount, now - q.start < q.timeout ? W - (uint64_t)(now - q.start) * W / q.timeout : 0);
    } else if (page == PG_STATUS && !saverShowing) {
      updateStatus();
    } else if (page == PG_STATS) {
      updateStats();
    }
    if (page == PG_MONITOR) show(monBody, pcAt && now - pcAt < 5000);
    if (page == PG_SAVER && more == MORE_BLE) updateBle();
  }
}

static void updateBrightness(uint32_t now) {
  static uint32_t lastLight = 0;
  if (now - lastLight >= 20) {
    lastLight = now;
    if (state != "ask") needsSince = 0;
    else if (!needsSince) needsSince = now | 1;
    // Night dimming follows the computer's clock; a touch, a question or a long wait lights up again.
    if (finger.down) touchedAt = now;
    bool night = today && (hourNow >= NIGHT_FROM || hourNow < NIGHT_UNTIL);
    bool nagging = needsSince && now - needsSince >= NAG_AFTER;
    static bool nagged = false;
    if (nagging && !nagged) play(SND_ASK);  // once, two minutes on
    nagged = nagging;
    bool awake = q.active || passkey || nagging || (touchedAt && now - touchedAt < 15000);
    static int screen = -1;
    int want = ecoSleep ? 0 : night && !awake ? SCREEN_LEVEL[level] / 4 : SCREEN_LEVEL[level];
    if (want != screen) lcd.setBrightness(screen = want);
  }
}

static void paintDirect(uint32_t now) {
  static uint32_t lastDirect = 0;
  if (!ecoSleep && !covered() && ((page == PG_GARDEN && !reading) || (page == PG_SAVER && more == MORE_SCENES) || saverShowing) && now - lastDirect >= 60) {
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
  handleBoot();
  if (turnAsked) {
    turnAsked = false;
    applyRotation((rotation + 1) & 3);
  }
  handlePower();
  uint32_t now = millis();
  pollTouch();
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
  lcd.present();  // the controller takes whole frames only
  delay(ecoSleep ? 40 : 2);
}
