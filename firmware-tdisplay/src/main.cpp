// Claude Code companion for the ESP32-S3 0.96" dongle (160x80): LVGL interface, Bluetooth, garden.
//
// Same serial protocol as the CYD (firmware-cyd/src/main.cpp) and the first dongle firmware, so the computer side
// needs no change. Understood here:
//   ?   S state title detail sessions   T done tools allowed denied   P id tool text allowable seconds   X id
//   M ... (PC monitor)   U ... (usage)   F fullAt secs   R workMin waitMin strip slot   W number [...]   G date hour visited
//   PAGE n | PAGE? | SHOT | PEEK | LETTER | PUT name size | RELOAD | AUTH nonce | KEY hex | PAIR | FORGET | SAVER n
// This board only displays: it never answers a permission question. On P it shows the card and says  D id show
// (so the PC opens its own dialog at once); X id clears it. It reports the visible page with  V name.
#include <Arduino.h>
#include <Preferences.h>
#ifdef BOARD_TDISPLAY
#include <LittleFS.h>
#define SD_MMC LittleFS  // no card slot: the sprites and the garden live in the chip's own flash
#else
#include <SD_MMC.h>
#endif
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lvgl.h>

#include "../../firmware/src/letter.h"

#ifdef BOARD_TDISPLAY
// LilyGO T-Display S3: 170x320 on an 8-bit parallel bus, two buttons, no SD card. Every page, scene and the
// garden are drawn at the panel's own resolution (the BIG branches below), in landscape and portrait.
class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panel;
  lgfx::Bus_Parallel8 bus;

 public:
  Panel() {
    auto b = bus.config();
    b.freq_write = 20000000;
    b.pin_wr = 8;
    b.pin_rd = 9;
    b.pin_rs = 7;
    int d[8] = {39, 40, 41, 42, 45, 46, 47, 48};
    b.pin_d0 = d[0]; b.pin_d1 = d[1]; b.pin_d2 = d[2]; b.pin_d3 = d[3];
    b.pin_d4 = d[4]; b.pin_d5 = d[5]; b.pin_d6 = d[6]; b.pin_d7 = d[7];
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 6;
    p.pin_rst = 5;
    p.panel_width = 170;
    p.panel_height = 320;
    p.offset_x = 35;
    p.invert = true;
    p.rgb_order = false;
    p.readable = false;
    panel.config(p);
    setPanel(&panel);
  }
};

#else
class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ST7735S panel;
  lgfx::Bus_SPI bus;

 public:
  Panel() {
    auto b = bus.config();
    b.spi_host = SPI2_HOST;
    b.freq_write = 40000000;
    b.pin_sclk = 10;
    b.pin_mosi = 11;
    b.pin_miso = -1;
    b.pin_dc = 13;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 12;
    p.pin_rst = 14;
    p.panel_width = 80;
    p.panel_height = 160;
    p.memory_width = 132;
    p.memory_height = 162;
    p.offset_x = 26;
    p.offset_y = 1;
    p.invert = true;
    p.rgb_order = false;
    p.readable = false;
    panel.config(p);
    setPanel(&panel);
  }
};

#endif

static Panel lcd;
static LGFX_Sprite canvas(&lcd);  // the garden is drawn here (garden.h), then shown by LVGL
static Preferences prefs;
static const int BUTTON = 0;
#ifdef BOARD_TDISPLAY
static const int BUTTON2 = 14, DEFAULT_ROT = 1;  // the second button turns the screen
static const bool BIG = true;  // drawn at the panel's own 320x170 / 170x320, not scaled up
static const char *BOARD = "tdisplay";
#else
static const int DEFAULT_ROT = 3;
static const bool BIG = false;
static const char *BOARD = "dongle";
#endif
// The screen is 160x80 on its side (rotation 1 and 3) or 80x160 upright (0 and 2). The page layouts are built
// once at start for the chosen way up: a long press picks the next one and restarts the board.
static int W = 160, H = 80;
static bool portrait = false;
static const int PIXELS = BIG ? 320 * 170 : 160 * 80;
static bool sdOk = false;
static uint8_t rotation = 3;  // 0..3, quarter turns

#include "ble.h"
#include "../../firmware/src/garden.h"
#include "zen.h"
#include "scenes.h"
#include "garden_art.h"

// ---------------------------------------------------------------- state

#define C_BG lv_color_hex(0x0E1116)
#define C_CARD lv_color_hex(0x1A2029)
#define C_TRACK lv_color_hex(0x2B3442)
#define C_TEXT lv_color_hex(0xF2F4F8)
#define C_MUTED lv_color_hex(0x98A2B3)
#define C_CLAY lv_color_hex(0xD97757)
#define C_GREEN lv_color_hex(0x5ADC78)
#define C_YELLOW lv_color_hex(0xFFD640)
#define C_RED lv_color_hex(0xFF6B6B)
#define C_BLUE lv_color_hex(0x5AAAFF)

static const char *NAMES[] = {"sleep", "idle", "think", "type", "read", "search", "run", "web", "agents", "ask", "done", "oops"};
static const int ANIM_COUNT = sizeof(NAMES) / sizeof(NAMES[0]);
struct Anim {
  uint8_t w = 0, h = 0, frames = 0, dur = 10;
  uint16_t *data = nullptr;
};
static Anim anims[ANIM_COUNT];

static String state = "sleep", title = "zzz", detail = "waiting for Claude";
static int sessions = 0;
static long cDone = 0, cTools = 0, cAllow = 0, cDeny = 0;
static uint32_t stateSince = 0, quietSince = 0;
// ---------------------------------------------------------------- battery

// The LiPo is on GPIO4 through a 1:2 divider. Percent comes from the usual single-cell curve; "charging" is a
// guess from the voltage rising, since the board has no pin that says so.
static struct Battery {
  int mv = 0, pct = -1;  // pct -1: no battery seen
  bool charging = false;
  uint32_t sampled = 0, trendAt = 0;
  int trendMv = 0;
  bool simulated = false, usb = false;  // BATSIM, for pictures
  int lastPct = -1;
  float filt = 0;
  uint32_t dropAt = 0;
} bat;

static int batPercent(int mv) {
  static const int pts[][2] = {{3300, 0}, {3500, 8}, {3600, 18}, {3700, 35}, {3800, 55}, {3900, 72}, {4000, 85}, {4100, 94}, {4200, 100}};
  if (mv <= pts[0][0]) return 0;
  for (int i = 1; i < 9; i++)
    if (mv <= pts[i][0]) return pts[i - 1][1] + (pts[i][1] - pts[i - 1][1]) * (mv - pts[i - 1][0]) / (pts[i][0] - pts[i - 1][0]);
  return 100;
}

// The percent comes from the voltage (the curve above), which is only a guess: a battery's voltage sags while the screen
// is lit and bounces back at rest. So the voltage is averaged over about 30 s, and the percent only goes down one point
// at a time (and up only when the battery has clearly recovered). On USB the pin sits near 4.6 V whatever the battery
// does, so nothing can be measured: the percent is the last one seen on the battery, and rises by an estimate of
// the charging (a 400 mAh battery at about 300 mA, one point every 50 s; the charger finishes sooner than a slower guess said).
static void batSample() {
  uint32_t now = millis();
  if (bat.simulated || (bat.sampled && now - bat.sampled < 3000)) return;
  bat.sampled = now;
  long sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(4);
  int mv = (int)(sum / 16) * 2;
  bat.mv = mv;
  bat.usb = mv > 4500;
  if (bat.usb) {
    static uint32_t since = 0;
    if (!since) since = now;
    bat.filt = 0;
    bat.charging = bat.lastPct >= 0;
    if (bat.lastPct >= 0 && bat.lastPct < 100 && now - since >= 50000) {
      since = now;
      bat.lastPct++;
      if (bat.lastPct % 5 == 0) prefs.putChar("batpct", bat.lastPct);
    }
    bat.pct = bat.lastPct;
    if (!bat.lastPct) since = 0;
    return;
  }
  bat.charging = false;
  if (mv < 2600) {
    bat.pct = -1;
    return;
  }
  bat.filt = bat.filt ? bat.filt * 0.9f + mv * 0.1f : mv;
  int now_pct = batPercent((int)bat.filt);
  if (bat.pct < 0 || bat.lastPct < 0) bat.pct = now_pct;
  else if (now_pct > bat.pct + 4) bat.pct = now_pct;
  else if (now_pct < bat.pct && now - bat.dropAt >= 20000) {
    bat.pct--;
    bat.dropAt = now;
  }
  if (bat.pct >= 0 && bat.pct != bat.lastPct && (bat.lastPct < 0 || abs(bat.pct - bat.lastPct) >= 3)) {
    bat.lastPct = bat.pct;
    prefs.putChar("batpct", bat.pct);
  }
}

// The pages in the order the buttons go through them. The saver and Bluetooth pages are only reached from "More".
enum Page { PG_STATUS, PG_MONITOR, PG_STATS, PG_SAVER, PG_GARDEN, PG_BLUETOOTH, PG_MORE, PAGE_COUNT };
static const char *PAGE_NAME[] = {"status", "monitor", "stats", "saver", "garden", "bluetooth", "more"};
static const int CYCLE[] = {PG_STATUS, PG_MONITOR, PG_STATS, PG_GARDEN, PG_MORE};
static const int CYCLE_LEN = sizeof(CYCLE) / sizeof(CYCLE[0]);
static int page = PG_STATUS;

static struct {
  long ramFree = 0, ramTotal = 0, diskFree = 0, diskTotal = 0, down = 0, up = 0;
  int cpu = 0, gpu = -1, temp = -1;
  uint32_t at = 0;
} pc;
static struct {
  int sPct = -1, sSecs = -1, wPct = -1;
  String wWhen;
} usage;
static String fullAt;
static long fullIn = -1;
static String dayStrip;
static int daySlot = -1, workMin = -1, waitMin = -1;
static struct {
  uint32_t number = 0, seen = 0;
  int minutes = 0, tasks = 0, before = -1, now = -1;
  String projects, waiting;
} recap;

struct Question {  // what Claude is asking, shown to get your attention: it is answered on the PC
  bool active = false;
  String id, tool, text;
  uint32_t start = 0;
} q;
static const uint32_t ASK_SHOWN = 600000;  // a card nobody cleared goes away after ten minutes
static uint32_t gardenHold = 0, pressedAt = 0;

// Screensaver scenes are drawn live (scenes.h), 5 of them, plus the zen garden.
static const uint32_t SAVER_AFTER = 30000, SCENE_TIME = 24000;
static const int ZEN_ID = 100;  // what is kept: -1 the scenes in turn, 0.. one of them, ZEN_ID the zen garden
static int saverChoice = -1, saverCount = 0, saverScene = -1, saverFrame = -1, saverNext = 0;
static uint32_t tagUntil = 0;
static LGFX_Sprite *zenCanvas = nullptr;
static uint32_t sceneStart = 0;
static bool saverShowing = false;

static String ascii(const String &s) {  // the fonts hold plain ASCII
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == 0x1F) out += '\n';
    else if ((uint8_t)c < 0x80 && (c >= ' ' || c == '\n')) out += c;
  }
  return out;
}

static String duration(long secs) {
  if (secs < 0) return "--";
  if (secs < 3600) return String(secs / 60) + " min";
  return String(secs / 3600) + " h " + String(secs % 3600 / 60) + " min";
}

static String shortSpan(long secs) {  // 95 -> "1m", 8100 -> "2h15", 200000 -> "2d8h"
  if (secs >= 86400) return String(secs / 86400) + "d" + String(secs % 86400 / 3600) + "h";
  if (secs >= 3600) return String(secs / 3600) + "h" + String(secs % 3600 / 60 < 10 ? "0" : "") + String(secs % 3600 / 60);
  return String(max(secs / 60, 1L)) + "m";
}

// ---------------------------------------------------------------- widgets

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t colour, int radius, int opa = LV_OPA_COVER) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, colour, 0);
  lv_obj_set_style_bg_opa(o, opa, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t *text(lv_obj_t *parent, int x, int y, const lv_font_t *font, lv_color_t colour, const char *s = "") {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_pos(l, x, y);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, colour, 0);
  lv_label_set_text(l, s);
  return l;
}

static void put(lv_obj_t *label, const String &s) {  // only touch a label when it changes: every set_text redraws
  if (strcmp(lv_label_get_text(label), s.c_str())) lv_label_set_text(label, s.c_str());
}

static void show(lv_obj_t *o, bool visible) {
  if (visible == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (visible) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *bar(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t colour) {
  lv_obj_t *b = lv_bar_create(parent);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_bg_color(b, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(b, colour, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_radius(b, h / 2, LV_PART_MAIN);
  lv_obj_set_style_radius(b, h / 2, LV_PART_INDICATOR);
  lv_obj_set_style_anim_time(b, 400, 0);
  lv_bar_set_range(b, 0, 100);
  return b;
}

static void arcExec(void *o, int32_t v) { lv_arc_set_value((lv_obj_t *)o, v); }

static lv_obj_t *ring(lv_obj_t *parent, int x, int y, int d, lv_color_t colour, lv_obj_t **label) {
  lv_obj_t *a = lv_arc_create(parent);
  lv_obj_set_pos(a, x, y);
  lv_obj_set_size(a, d, d);
  lv_arc_set_rotation(a, 135);
  lv_arc_set_bg_angles(a, 0, 270);
  lv_arc_set_range(a, 0, 100);
  lv_obj_remove_style(a, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(a, 5, LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, 5, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_arc_color(a, colour, LV_PART_INDICATOR);
  *label = text(a, 0, 0, &lv_font_montserrat_10, C_TEXT, "--");
  lv_obj_center(*label);
  return a;
}

static void setRing(lv_obj_t *a, int value, lv_color_t colour) {
  value = constrain(value, 0, 100);
  if (lv_arc_get_value(a) != value) {
    lv_anim_t an;
    lv_anim_init(&an);
    lv_anim_set_var(&an, a);
    lv_anim_set_exec_cb(&an, arcExec);
    lv_anim_set_values(&an, lv_arc_get_value(a), value);
    lv_anim_set_time(&an, 450);
    lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
    lv_anim_start(&an);
  }
  lv_obj_set_style_arc_color(a, colour, LV_PART_INDICATOR);
}

static void slide(lv_obj_t *o, int from, int to, bool hideAtEnd) {
  lv_anim_t an;
  lv_anim_init(&an);
  lv_anim_set_var(&an, o);
  lv_anim_set_exec_cb(&an, (lv_anim_exec_xcb_t)lv_obj_set_x);
  lv_anim_set_values(&an, from, to);
  lv_anim_set_time(&an, 220);
  lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
  if (hideAtEnd) lv_anim_set_ready_cb(&an, [](lv_anim_t *a) { lv_obj_add_flag((lv_obj_t *)a->var, LV_OBJ_FLAG_HIDDEN); });
  lv_anim_start(&an);
}

// ---------------------------------------------------------------- animations (SD card)

static void closeSaver() {
  saverScene = saverFrame = -1;
}

static int loadAnims() {
  closeSaver();
  saverCount = SCENE_COUNT;
  int n = 0;
  for (int i = 0; i < ANIM_COUNT; i++) {
    Anim &a = anims[i];
    free(a.data);
    a = Anim();
    if (!sdOk) continue;
    File f = SD_MMC.open(String("/anim/") + NAMES[i] + ".anm");
    if (!f) continue;
    uint8_t head[8];
    if (f.read(head, 8) == 8 && memcmp(head, "ANM1", 4) == 0 && head[4] <= 64 && head[5] <= 64 && head[6]) {
      size_t size = (size_t)head[4] * head[5] * head[6] * 2;
      uint16_t *data = (uint16_t *)ps_malloc(size);
      if (data && f.read((uint8_t *)data, size) == size) {
        a.w = head[4];
        a.h = head[5];
        a.frames = head[6];
        a.dur = head[7] ? head[7] : 10;
        a.data = data;
        n++;
      } else {
        free(data);
      }
    }
    f.close();
  }
  return n;
}

static void mountSd() {  // a card that was busy at restart may refuse the first mount
#ifdef BOARD_TDISPLAY
  sdOk = LittleFS.begin(true);  // formats the flash store the first time only
#else
  sdOk = SD_MMC.begin("/sdcard", false, false);
  if (!sdOk) {
    SD_MMC.end();
    sdOk = SD_MMC.begin("/sdcard", true, false);
  }
  if (!sdOk) SD_MMC.end();
#endif
}

// ---------------------------------------------------------------- the screens

static lv_obj_t *views[PAGE_COUNT];
static lv_obj_t *topLayer;  // question, answer flash, recap, screensaver

// Status
static int LINE = 11;  // clip boxes hold whole lines (set at start from the font)
static int DETAIL_LINES = 3, ASK_LINES = 3, DETAIL_H = 3 * LINE + 1, ASK_H = 3 * LINE + 1;
static lv_obj_t *batLabel, *lowBox = nullptr;
// The list of sessions and agents (the "A" message), shown instead of the title when there are several.
static const int MAX_ROWS = 8, ROWS_SHOWN = 4;
static lv_obj_t *rowBox[MAX_ROWS], *rowDot[MAX_ROWS], *rowName[MAX_ROWS], *rowWhat[MAX_ROWS], *rowTime[MAX_ROWS];
static struct { String state; long secs = 0; } rowInfo[MAX_ROWS];
static int rowCount = 0;
static uint32_t rowsAt = 0;
static uint32_t lowAt = 0, lowShownAt = 0;
enum MoreRow { R_BACK, R_SAVER, R_BLUETOOTH, R_BRIGHT, R_BATTERY, R_DIMBAT, R_TURN, R_OFF, MORE_ROWS };
static lv_obj_t *moreList, *moreCard[MORE_ROWS], *moreSub[MORE_ROWS], *moreRight[MORE_ROWS], *moreSeg[3], *moreSegLabel[3], *moreSwitch;
static lv_obj_t *btBtn[3], *btBtnLabel[3], *saverHint;
static int moreSel = 0, btSel = 0;
static bool saverChoosing = false;  // the screensaver preview: one button flips through, the other keeps the one on screen
static uint8_t brightness = 1;  // 0 low, 1 medium, 2 high
static bool ecoSleep = false;
static uint32_t offArmedAt = 0;
static uint32_t ECO_AFTER = 60000;  // ms; ECO changes it for tests
static bool batSaver = false;   // eco mode: on battery and idle, the screen goes off
static lv_obj_t *glow, *critter, *titleLabel, *detailBox, *detailLabel, *timeLabel, *dots[6], *activity;
// The mascot: 12 animations x 8 frames of 120x120 pixels (RGB565 + alpha), drawn by assets/make_mascot.py and
// embedded in the firmware, so there is nothing to upload and no SD card is needed.
extern const uint8_t mascotData[] asm("_binary_assets_mascot_bin_start");
static const int CR = 120, MASCOT_FRAMES = 8;
static const uint8_t MASCOT_MS[] = {30, 22, 18, 11, 20, 15, 9, 15, 15, 13, 10, 14};  // per frame, in 10 ms, in NAMES order
static lv_img_dsc_t critterDsc;
static int critterShown = -1;

// Monitor
static lv_obj_t *monTile[4], *monTitle[4], *monUnit[4], *monValue[4], *monBar[4], *noData;

// Stats
static lv_obj_t *usePct[2], *useName[2], *useDetail[2], *useBar[2];

// Garden / saver
static lv_obj_t *gardenImg, *saverImg, *saverNone, *saverTag, *saverTagLabel;
static lv_img_dsc_t gardenDsc, saverDsc;
static uint16_t *saverBuf = nullptr;

// Bluetooth
static lv_obj_t *btState, *btName, *btCount, *btHelp, *btCode;

// Overlays
static lv_obj_t *ask, *askTool, *askText, *askHint, *recapBox;
static lv_obj_t *recapTitle, *recapTasks, *recapWait, *recapLimit;

static lv_color_t stateColour(const String &s) {
  if (s == "done") return C_GREEN;
  if (s == "oops") return C_RED;
  if (s == "sleep" || s == "idle") return C_BLUE;
  if (s == "ask") return C_YELLOW;
  return C_CLAY;
}
static bool quiet(const String &s) { return s == "idle" || s == "sleep"; }
static bool busy() { return !quiet(state) && state != "done" && state != "oops"; }

// ---- the T-Display S3 (BIG): the same pages drawn for 320x170 and 170x320 pixels ----

static void buildStatusBig(lv_obj_t *v) {
  int gx = portrait ? 15 : 6, gy = portrait ? 4 : 15;
  glow = box(v, gx, gy, 140, 140, C_CLAY, LV_RADIUS_CIRCLE, 40);
  critterDsc.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
  critterDsc.header.w = CR;
  critterDsc.header.h = CR;
  critterDsc.data_size = CR * CR * 3;
  critterDsc.data = mascotData;
  critter = lv_img_create(v);
  lv_img_set_src(critter, &critterDsc);
  lv_obj_set_pos(critter, gx + 10, gy + 10);
  int tx = portrait ? 6 : 156, tw = portrait ? 158 : 158;
  titleLabel = text(v, tx, portrait ? 150 : 8, &lv_font_montserrat_32, C_CLAY);
  lv_obj_set_width(titleLabel, tw);
  lv_label_set_long_mode(titleLabel, LV_LABEL_LONG_DOT);
  detailBox = box(v, tx, portrait ? 192 : 50, tw + 2, DETAIL_H, C_BG, 0, LV_OPA_TRANSP);
  detailLabel = text(detailBox, 0, 0, &lv_font_montserrat_20, C_TEXT);
  lv_obj_set_width(detailLabel, tw);
  lv_label_set_long_mode(detailLabel, LV_LABEL_LONG_WRAP);
  timeLabel = text(v, tx, portrait ? 296 : 142, &lv_font_montserrat_16, C_MUTED);
  for (int i = 0; i < 6; i++) dots[i] = box(v, W - 16 - i * 16, portrait ? 298 : 146, 12, 12, C_CLAY, LV_RADIUS_CIRCLE);
  activity = box(v, 0, H - 3, 68, 3, C_CLAY, 1);
  // Battery: a lightning bolt and the percent, yellow while charging and red below 20%.
  batLabel = text(v, 6, 3, &lv_font_montserrat_14, C_MUTED, "");
  int rx = portrait ? 3 : 156, rw = portrait ? W - 6 : W - 158, ry = portrait ? 150 : 4;
  for (int i = 0; i < MAX_ROWS; i++) {
    rowBox[i] = box(v, rx, ry + (i % ROWS_SHOWN) * 40, rw, 38, C_CARD, 8);
    rowDot[i] = box(rowBox[i], 7, 14, 10, 10, C_CLAY, LV_RADIUS_CIRCLE);
    rowName[i] = text(rowBox[i], 22, 2, &lv_font_montserrat_16, C_TEXT);
    rowWhat[i] = text(rowBox[i], 22, 20, &lv_font_montserrat_14, C_MUTED);
    rowTime[i] = text(rowBox[i], 0, 4, &lv_font_montserrat_14, C_MUTED);
    lv_obj_set_width(rowWhat[i], rw - 28);
    lv_label_set_long_mode(rowWhat[i], LV_LABEL_LONG_DOT);
    show(rowBox[i], false);
  }
  lv_anim_t an;
  lv_anim_init(&an);
  lv_anim_set_var(&an, activity);
  lv_anim_set_exec_cb(&an, (lv_anim_exec_xcb_t)lv_obj_set_x);
  lv_anim_set_values(&an, -68, W);
  lv_anim_set_time(&an, 1300);
  lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&an);
  lv_anim_init(&an);  // the glow breathes
  lv_anim_set_var(&an, glow);
  lv_anim_set_exec_cb(&an, [](void *o, int32_t x) { lv_obj_set_style_bg_opa((lv_obj_t *)o, x, 0); });
  lv_anim_set_values(&an, 25, 70);
  lv_anim_set_time(&an, 1800);
  lv_anim_set_playback_time(&an, 1800);
  lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&an, lv_anim_path_ease_in_out);
  lv_anim_start(&an);
}

static void buildMonitorBig(lv_obj_t *v) {
  const char *titles[] = {"RAM free", "Disk free", "CPU load", "GPU load"};
  for (int i = 0; i < 4; i++) {
    monTile[i] = portrait ? box(v, 4, 4 + i * 79, 162, 75, C_CARD, 10) : box(v, 4 + i % 2 * 160, 4 + i / 2 * 84, 156, 80, C_CARD, 10);
    int th = portrait ? 75 : 80;
    monBar[i] = bar(monTile[i], 7, 7, 9, th - 14, C_GREEN);
    lv_obj_set_style_radius(monBar[i], 4, LV_PART_MAIN);
    lv_obj_set_style_radius(monBar[i], 4, LV_PART_INDICATOR);
    monTitle[i] = text(monTile[i], 26, 4, &lv_font_montserrat_16, C_MUTED, titles[i]);
    monUnit[i] = text(monTile[i], 26, 40, &lv_font_montserrat_20, C_MUTED, "");
    monValue[i] = text(monTile[i], 24, portrait ? 24 : 26, &lv_font_montserrat_40, C_TEXT, "--");
  }
  noData = text(v, 0, H / 2 - 26, &lv_font_montserrat_24, C_MUTED, "no data\nfrom the PC");
  lv_obj_set_width(noData, W);
  lv_obj_set_style_text_align(noData, LV_TEXT_ALIGN_CENTER, 0);
}

static void buildStatsBig(lv_obj_t *v) {
  const char *names[] = {"5 hours", "7 days"};
  for (int i = 0; i < 2; i++) {
    if (portrait) {
      int top = i * 160;
      usePct[i] = text(v, 8, top + 4, &lv_font_montserrat_48, C_TEXT, "--");
      useName[i] = text(v, 8, top + 62, &lv_font_montserrat_28, C_CLAY, names[i]);
      useDetail[i] = text(v, 8, top + 98, &lv_font_montserrat_20, C_MUTED, "");
      lv_obj_set_width(useDetail[i], 154);
      lv_label_set_long_mode(useDetail[i], LV_LABEL_LONG_WRAP);
      useBar[i] = bar(v, 8, top + 142, 154, 10, C_BLUE);
    } else {
      int top = i * 85;
      usePct[i] = text(v, 10, top + 4, &lv_font_montserrat_48, C_TEXT, "--");
      useName[i] = text(v, 160, top + 6, &lv_font_montserrat_28, C_CLAY, names[i]);
      useDetail[i] = text(v, 160, top + 38, &lv_font_montserrat_20, C_MUTED, "");
      useBar[i] = bar(v, 10, top + 66, 300, 10, C_BLUE);
    }
  }
}

static void buildBluetoothBig(lv_obj_t *v) {
  int w = W - 12;
  String shown = bleName;
  if (portrait && shown.lastIndexOf(' ') > 0) shown.setCharAt(shown.lastIndexOf(' '), '\n');
  btName = text(v, 6, 4, &lv_font_montserrat_24, C_CLAY, shown.c_str());
  btState = text(v, 6, portrait ? 66 : 34, &lv_font_montserrat_28, C_TEXT);
  btCount = text(v, 6, portrait ? 142 : 70, &lv_font_montserrat_16, C_MUTED);
  btCode = text(v, 0, portrait ? 80 : 42, portrait ? &lv_font_montserrat_40 : &lv_font_montserrat_48, C_YELLOW, "");
  lv_obj_set_width(btCode, W);
  lv_obj_set_style_text_align(btCode, LV_TEXT_ALIGN_CENTER, 0);
  btHelp = text(v, 6, portrait ? 176 : 90, &lv_font_montserrat_16, C_MUTED);
  for (lv_obj_t *l : {btName, btState, btCount, btHelp}) {
    lv_obj_set_width(l, w);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  }
  if (!portrait) lv_label_set_long_mode(btName, LV_LABEL_LONG_DOT);
  const char *label[3] = {"Pair", "Forget", "Back"};
  int bw = (W - 8 - 2 * 6) / 3, by = H - 40;
  for (int i = 0; i < 3; i++) {
    btBtn[i] = box(v, 4 + i * (bw + 6), by, bw, 34, C_TRACK, 8);
    btBtnLabel[i] = text(btBtn[i], 0, portrait ? 10 : 6, portrait ? &lv_font_montserrat_14 : &lv_font_montserrat_20, C_TEXT, label[i]);
    lv_obj_set_width(btBtnLabel[i], bw);
    lv_obj_set_style_text_align(btBtnLabel[i], LV_TEXT_ALIGN_CENTER, 0);
  }
}

static void buildOverlaysBig(lv_obj_t *top) {
  ask = box(top, 0, 0, W, H, C_BG, 0);
  box(ask, 0, 0, W, 32, C_YELLOW, 0);
  askTool = text(ask, 8, 2, &lv_font_montserrat_24, lv_color_black());
  lv_obj_set_width(askTool, W - 12);
  lv_label_set_long_mode(askTool, LV_LABEL_LONG_DOT);
  lv_obj_t *clip = box(ask, 6, 38, W - 12, ASK_H, C_BG, 0, LV_OPA_TRANSP);
  askText = text(clip, 0, 0, &lv_font_montserrat_20, C_TEXT);
  lv_obj_set_width(askText, W - 12);
  lv_label_set_long_mode(askText, LV_LABEL_LONG_WRAP);
  askHint = text(ask, 6, H - 26, &lv_font_montserrat_16, C_MUTED);
  lv_obj_set_width(askHint, W - 12);
  lv_label_set_long_mode(askHint, LV_LABEL_LONG_WRAP);
  show(ask, false);

  lowBox = box(top, 0, 0, W, H, C_BG, 0);
  box(lowBox, 0, 0, W, 6, C_RED, 0);
  lv_obj_t *bolt = text(lowBox, 0, portrait ? 60 : 14, &lv_font_montserrat_48, C_RED, LV_SYMBOL_CHARGE);
  lv_obj_t *l1 = text(lowBox, 0, portrait ? 120 : 70, &lv_font_montserrat_32, C_RED, portrait ? "Low\nbattery" : "Low battery");
  lv_obj_t *l2 = text(lowBox, 0, portrait ? 220 : 112, &lv_font_montserrat_20, C_TEXT, "Please charge");
  for (lv_obj_t *l : {bolt, l1, l2}) {
    lv_obj_set_width(l, W);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  }
  show(lowBox, false);

  recapBox = box(top, 0, 0, W, H, C_BG, 0);
  int y[5] = {portrait ? 10 : 6, portrait ? 76 : 44, portrait ? 150 : 88, portrait ? 244 : 116, portrait ? 292 : 144};
  recapTitle = text(recapBox, 0, y[0], &lv_font_montserrat_28, C_CLAY, "While you were away");
  recapTasks = text(recapBox, 0, y[1], &lv_font_montserrat_28, C_TEXT);
  recapWait = text(recapBox, 0, y[2], &lv_font_montserrat_20, C_GREEN);
  recapLimit = text(recapBox, 0, y[3], &lv_font_montserrat_20, C_TEXT);
  text(recapBox, 0, y[4], &lv_font_montserrat_16, C_MUTED, "tap to close");
  for (lv_obj_t *l : {recapTitle, recapTasks, recapWait, recapLimit, lv_obj_get_child(recapBox, -1)}) {
    lv_obj_set_width(l, W - 8);
    lv_obj_set_x(l, 4);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, portrait ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
  }
  show(recapBox, false);
}

static void buildStatus(lv_obj_t *v) {
  if (BIG) return buildStatusBig(v);
  int gx = portrait ? 7 : 1, gy = portrait ? 4 : 8;
  glow = box(v, gx, gy, 66, 66, C_CLAY, LV_RADIUS_CIRCLE, 40);
  critterDsc.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
  critterDsc.header.w = CR;
  critterDsc.header.h = CR;
  critterDsc.data_size = CR * CR * 3;
  critterDsc.data = mascotData;
  critter = lv_img_create(v);
  lv_img_set_src(critter, &critterDsc);
  lv_obj_set_pos(critter, gx + 1, gy + 1);
  int tx = portrait ? 3 : 72, tw = portrait ? 74 : 86;
  titleLabel = text(v, tx, portrait ? 74 : 3, &lv_font_montserrat_14, C_CLAY);
  lv_obj_set_width(titleLabel, tw);
  lv_label_set_long_mode(titleLabel, LV_LABEL_LONG_DOT);
  detailBox = box(v, tx, portrait ? 93 : 22, tw + 2, DETAIL_H, C_BG, 0, LV_OPA_TRANSP);
  detailLabel = text(detailBox, 0, 0, &lv_font_montserrat_10, C_TEXT);
  lv_obj_set_width(detailLabel, tw);
  lv_label_set_long_mode(detailLabel, LV_LABEL_LONG_WRAP);
  timeLabel = text(v, tx, portrait ? 145 : 66, &lv_font_montserrat_10, C_MUTED);
  for (int i = 0; i < 6; i++) dots[i] = box(v, W - 7 - i * 8, portrait ? 148 : 68, 6, 6, C_CLAY, LV_RADIUS_CIRCLE);
  activity = box(v, 0, H - 2, 34, 2, C_CLAY, 1);
  lv_anim_t an;
  lv_anim_init(&an);
  lv_anim_set_var(&an, activity);
  lv_anim_set_exec_cb(&an, (lv_anim_exec_xcb_t)lv_obj_set_x);
  lv_anim_set_values(&an, -34, W);
  lv_anim_set_time(&an, 1300);
  lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&an);
  lv_anim_init(&an);  // the glow breathes
  lv_anim_set_var(&an, glow);
  lv_anim_set_exec_cb(&an, [](void *o, int32_t x) { lv_obj_set_style_bg_opa((lv_obj_t *)o, x, 0); });
  lv_anim_set_values(&an, 25, 70);
  lv_anim_set_time(&an, 1800);
  lv_anim_set_playback_time(&an, 1800);
  lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&an, lv_anim_path_ease_in_out);
  lv_anim_start(&an);
}

// Four numbers, big: free RAM, free disk, CPU load, GPU load. A tall bar on the left of each tile fills as it gets worse.
static void buildMonitor(lv_obj_t *v) {
  if (BIG) return buildMonitorBig(v);
  const char *titles[] = {"RAM free", "Disk free", "CPU load", "GPU load"};
  for (int i = 0; i < 4; i++) {
    monTile[i] = portrait ? box(v, 1, 2 + i * 39, 78, 37, C_CARD, 5) : box(v, 2 + i % 2 * 79, 2 + i / 2 * 39, 77, 37, C_CARD, 5);
    monBar[i] = bar(monTile[i], 3, 3, 5, 31, C_GREEN);
    lv_obj_set_style_radius(monBar[i], 2, LV_PART_MAIN);
    lv_obj_set_style_radius(monBar[i], 2, LV_PART_INDICATOR);
    monTitle[i] = text(monTile[i], 12, 1, &lv_font_montserrat_10, C_MUTED, titles[i]);
    monUnit[i] = text(monTile[i], 12, 20, &lv_font_montserrat_10, C_MUTED, "");
    monValue[i] = text(monTile[i], 11, 9, &lv_font_montserrat_24, C_TEXT, "--");
  }
  noData = text(v, 0, H / 2 - 12, &lv_font_montserrat_12, C_MUTED, "no data\nfrom the PC");
  lv_obj_set_width(noData, W);
  lv_obj_set_style_text_align(noData, LV_TEXT_ALIGN_CENTER, 0);
}

// The page is only the two plan limits, big enough to read from across a desk.
static void buildStats(lv_obj_t *v) {
  if (BIG) return buildStatsBig(v);
  const char *names[] = {"5 hours", "7 days"};
  for (int i = 0; i < 2; i++) {
    if (portrait) {  // one block of 80 rows each: the number, the name, the detail, the bar
      int top = i * 80;
      usePct[i] = text(v, 4, top + 2, &lv_font_montserrat_24, C_TEXT, "--");
      useName[i] = text(v, 4, top + 31, &lv_font_montserrat_14, C_CLAY, names[i]);
      useDetail[i] = text(v, 4, top + 48, &lv_font_montserrat_10, C_MUTED, "");
      lv_obj_set_width(useDetail[i], 74);
      lv_label_set_long_mode(useDetail[i], LV_LABEL_LONG_WRAP);
      useBar[i] = bar(v, 4, top + 68, 72, 6, C_BLUE);
    } else {
      int top = i * 40;
      usePct[i] = text(v, 5, top + 1, &lv_font_montserrat_24, C_TEXT, "--");
      useName[i] = text(v, 82, top + 3, &lv_font_montserrat_14, C_CLAY, names[i]);
      useDetail[i] = text(v, 82, top + 20, &lv_font_montserrat_10, C_MUTED, "");
      useBar[i] = bar(v, 5, top + 31, 150, 6, C_BLUE);
    }
  }
}

static void buildPictures(lv_obj_t *garden, lv_obj_t *top) {
  gardenDsc.header.cf = LV_IMG_CF_TRUE_COLOR;
  gardenDsc.header.w = W;
  gardenDsc.header.h = H;
  gardenDsc.data_size = W * H * 2;
  gardenDsc.data = (const uint8_t *)canvas.getBuffer();
  gardenImg = lv_img_create(garden);
  lv_img_set_src(gardenImg, &gardenDsc);
  lv_obj_set_pos(gardenImg, 0, 0);

  saverDsc.header.cf = LV_IMG_CF_TRUE_COLOR;
  saverDsc.header.w = W;
  saverDsc.header.h = H;
  saverDsc.data_size = W * H * 2;
  saverDsc.data = (const uint8_t *)saverBuf;
  saverImg = lv_img_create(top);
  lv_img_set_src(saverImg, &saverDsc);
  lv_obj_set_pos(saverImg, 0, 0);
  saverNone = text(top, 0, H / 2 - (BIG ? 12 : 6), BIG ? &lv_font_montserrat_24 : &lv_font_montserrat_12, C_MUTED, "no scenes");
  lv_obj_set_width(saverNone, W);
  lv_obj_set_style_text_align(saverNone, LV_TEXT_ALIGN_CENTER, 0);
  int tagW = BIG ? W - 24 : W - 28 + (portrait ? 24 : 0);
  int tagH = BIG ? 30 : 15;
  saverTag = box(top, (W - tagW) / 2, H - tagH - 3, tagW, tagH, lv_color_hex(0x000000), tagH / 2, 200);
  saverHint = text(saverTag, 0, 28, &lv_font_montserrat_14, C_MUTED);
  lv_obj_set_width(saverHint, tagW);
  lv_obj_set_style_text_align(saverHint, LV_TEXT_ALIGN_CENTER, 0);
  show(saverHint, false);
  saverTagLabel = text(saverTag, 0, BIG ? 4 : portrait ? 2 : 1, BIG ? &lv_font_montserrat_20 : portrait ? &lv_font_montserrat_10 : &lv_font_montserrat_12, C_TEXT);
  lv_obj_set_width(saverTagLabel, tagW);
  lv_obj_set_style_text_align(saverTagLabel, LV_TEXT_ALIGN_CENTER, 0);
  show(saverImg, false);
  show(saverNone, false);
  show(saverTag, false);
}

// "More", in the look of the CYD's: a card per setting with its name, a line below it and a control on the right
// (an arrow, a row of choices, a switch). One button moves the highlight, the other one acts.
static lv_obj_t *moreControl(lv_obj_t *card, int w, int h, int ch) {
  lv_obj_t *c = box(card, portrait ? 12 : W - 8 - 8 - w, portrait ? ch - h - 6 : (ch - h) / 2, w, h, C_BG, 0, LV_OPA_TRANSP);
  return c;
}

static void buildMore(lv_obj_t *v) {
  int ch = portrait ? 76 : 44, gap = 4, cw = W - 8;
  moreList = box(v, 0, 0, W, H, C_BG, 0);
  lv_obj_add_flag(moreList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(moreList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(moreList, LV_SCROLLBAR_MODE_OFF);
  const char *names[MORE_ROWS] = {"Back", "Screensaver", "Bluetooth", "Brightness", "Battery", "Eco mode", "Turn screen", "Power off"};
  for (int i = 0; i < MORE_ROWS; i++) {
    moreCard[i] = box(moreList, 4, 4 + i * (ch + gap), cw, ch, C_CARD, 8);
    lv_obj_set_style_border_color(moreCard[i], C_CLAY, 0);
    lv_obj_set_style_border_width(moreCard[i], 2, 0);
    lv_obj_set_style_border_opa(moreCard[i], LV_OPA_TRANSP, 0);
    text(moreCard[i], 12, portrait ? 4 : 2, &lv_font_montserrat_20, C_TEXT, names[i]);
    moreSub[i] = text(moreCard[i], 12, portrait ? 30 : 24, &lv_font_montserrat_14, C_MUTED);
    lv_obj_set_width(moreSub[i], portrait ? cw - 24 : cw - 24 - 130);
    lv_label_set_long_mode(moreSub[i], LV_LABEL_LONG_DOT);
    moreRight[i] = nullptr;
    if (i == R_SAVER || i == R_BLUETOOTH || i == R_TURN) {  // an arrow: it opens something
      moreRight[i] = text(moreCard[i], cw - 34, portrait ? 34 : 10, &lv_font_montserrat_20, C_CLAY, LV_SYMBOL_RIGHT);
    } else if (i == R_BATTERY) {
      moreRight[i] = text(moreCard[i], cw - 100, portrait ? 6 : 8, &lv_font_montserrat_24, C_TEXT);
      lv_obj_set_width(moreRight[i], 88);
      lv_obj_set_style_text_align(moreRight[i], LV_TEXT_ALIGN_RIGHT, 0);
    } else if (i == R_BRIGHT) {
      const char *label[3] = {"Low", "Mid", "High"};
      int pitch = portrait ? 50 : 52, sw = pitch - 4;
      lv_obj_t *row = moreControl(moreCard[i], 3 * pitch, 28, ch);
      for (int k = 0; k < 3; k++) {
        moreSeg[k] = box(row, k * pitch, 0, sw, 28, C_TRACK, 8);
        moreSegLabel[k] = text(moreSeg[k], 0, 4, &lv_font_montserrat_16, C_TEXT, label[k]);
        lv_obj_set_width(moreSegLabel[k], sw);
        lv_obj_set_style_text_align(moreSegLabel[k], LV_TEXT_ALIGN_CENTER, 0);
      }
    } else if (i == R_DIMBAT) {
      lv_obj_t *row = moreControl(moreCard[i], 52, 28, ch);
      moreSwitch = lv_switch_create(row);
      lv_obj_set_size(moreSwitch, 52, 28);
      lv_obj_set_pos(moreSwitch, 0, 0);
      lv_obj_set_style_bg_color(moreSwitch, C_TRACK, LV_PART_MAIN);
      lv_obj_set_style_bg_color(moreSwitch, C_CLAY, (lv_style_selector_t)(LV_PART_INDICATOR | LV_STATE_CHECKED));
      lv_obj_clear_flag(moreSwitch, LV_OBJ_FLAG_CLICKABLE);
    }
  }
}

static void buildBluetooth(lv_obj_t *v) {
  if (BIG) return buildBluetoothBig(v);
  int w = W - 6;
  String shown = bleName;
  if (portrait && shown.lastIndexOf(' ') > 0) shown.setCharAt(shown.lastIndexOf(' '), '\n');
  btName = text(v, 3, 4, portrait ? &lv_font_montserrat_10 : &lv_font_montserrat_12, C_CLAY, shown.c_str());
  btState = text(v, 3, portrait ? 34 : 20, &lv_font_montserrat_12, C_TEXT);
  btCount = text(v, 3, portrait ? 66 : 34, &lv_font_montserrat_10, C_MUTED);
  btCode = text(v, 0, portrait ? 70 : 22, portrait ? &lv_font_montserrat_16 : &lv_font_montserrat_24, C_YELLOW, "");
  lv_obj_set_width(btCode, W);
  lv_obj_set_style_text_align(btCode, LV_TEXT_ALIGN_CENTER, 0);
  btHelp = text(v, 3, portrait ? 104 : 48, &lv_font_montserrat_10, C_MUTED);
  for (lv_obj_t *l : {btName, btState, btCount, btHelp}) {
    lv_obj_set_width(l, w);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  }
  if (!portrait) lv_label_set_long_mode(btName, LV_LABEL_LONG_DOT);
}

static void buildOverlays(lv_obj_t *top) {
  if (BIG) return buildOverlaysBig(top);
  ask = box(top, 0, 0, W, H, C_BG, 0);
  box(ask, 0, 0, W, 15, C_YELLOW, 0);
  askTool = text(ask, 4, 2, &lv_font_montserrat_12, lv_color_black());
  lv_obj_set_width(askTool, W - 6);
  lv_label_set_long_mode(askTool, LV_LABEL_LONG_DOT);
  lv_obj_t *clip = box(ask, 3, 18, W - 6, ASK_H, C_BG, 0, LV_OPA_TRANSP);
  askText = text(clip, 0, 0, &lv_font_montserrat_10, C_TEXT);
  lv_obj_set_width(askText, W - 6);
  lv_label_set_long_mode(askText, LV_LABEL_LONG_WRAP);
  askHint = text(ask, 3, portrait ? H - 26 : H - 18, &lv_font_montserrat_10, C_MUTED);
  lv_obj_set_width(askHint, W - 6);
  lv_label_set_long_mode(askHint, LV_LABEL_LONG_WRAP);
  show(ask, false);

  recapBox = box(top, 0, 0, W, H, C_BG, 0);
  int y3 = portrait ? 36 : 24, y4 = portrait ? 70 : 44, y5 = portrait ? 118 : 57, y6 = portrait ? 148 : 69;
  const lv_font_t *big = portrait ? &lv_font_montserrat_12 : &lv_font_montserrat_14;
  recapTitle = text(recapBox, 0, 3, big, C_CLAY, "While you were away");
  recapTasks = text(recapBox, 0, y3, big, C_TEXT);
  recapWait = text(recapBox, 0, y4, &lv_font_montserrat_10, C_GREEN);
  recapLimit = text(recapBox, 0, y5, &lv_font_montserrat_10, C_TEXT);
  text(recapBox, 0, y6, &lv_font_montserrat_10, C_MUTED, "tap to close");
  for (lv_obj_t *l : {recapTitle, recapTasks, recapWait, recapLimit, lv_obj_get_child(recapBox, -1)}) {
    lv_obj_set_width(l, W - 4);
    lv_obj_set_x(l, 2);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, portrait ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
  }
  show(recapBox, false);
}

static void buildUi() {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C_BG, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < PAGE_COUNT; i++) {
    views[i] = box(scr, 0, 0, W, H, C_BG, 0);
    show(views[i], i == page);
  }
  buildStatus(views[PG_STATUS]);
  buildMonitor(views[PG_MONITOR]);
  buildStats(views[PG_STATS]);
  buildBluetooth(views[PG_BLUETOOTH]);
  buildMore(views[PG_MORE]);
  topLayer = lv_layer_top();
  buildPictures(views[PG_GARDEN], topLayer);
  buildOverlays(topLayer);
}

// ---------------------------------------------------------------- talking

static void tell(const String &line) {
  Serial.println(line);
  bleSend(line);
}

static void setPage(int next) {
  next = constrain(next, 0, PAGE_COUNT - 1);
  if (next == page) return;
  int from = page;
  page = next;
  lv_obj_clear_flag(views[next], LV_OBJ_FLAG_HIDDEN);
  slide(views[next], next > from ? W : -W, 0, false);
  slide(views[from], 0, next > from ? -W : W, true);
  if (next != PG_BLUETOOTH) pairingUntil = 0;
  else btSel = 0;
  bleChanged = true;
  tell(String("V\t") + PAGE_NAME[page]);
}

// The card is only shown. Telling the PC so lets it open the normal dialog at once.
static void tellShown(const String &id) {
  Serial.printf("D\t%s\tshow\n", id.c_str());
  if (bleSecure && bleHasKey) bleSend("D\t" + id + "\tshow\t" + sign("D|" + id + "|show"));
}

static void hideQuestion() {
  q.active = false;
  show(ask, false);
}

static void askQuestion(const String &id, const String &tool, const String &body) {
  q.active = true;
  q.id = id;
  q.tool = tool;
  q.text = body;
  q.start = millis();
  int cut = tool.lastIndexOf("__");  // mcp__server__tool: the tool is what matters
  lv_label_set_text(askTool, (String("? ") + ascii(cut >= 0 ? tool.substring(cut + 2) : tool)).c_str());
  if (BIG) {  // a long tool name gets the smaller type before it is cut
    lv_point_t sz;
    lv_txt_get_size(&sz, lv_label_get_text(askTool), &lv_font_montserrat_24, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_style_text_font(askTool, sz.x <= lv_obj_get_width(askTool) ? &lv_font_montserrat_24 : &lv_font_montserrat_20, 0);
  }
  lv_label_set_text(askText, ascii(body).c_str());
  lv_obj_scroll_to_y(lv_obj_get_parent(askText), 0, LV_ANIM_OFF);
  lv_label_set_text(askHint, "answer on the PC");
  show(recapBox, false);
  show(ask, true);
  quietSince = millis();
  saverShowing = false;
  tellShown(id);
}

static void openRecap() {
  recap.seen = recap.number;
  tell("W!");
  put(recapTasks, recap.tasks == 1 ? String("1 task finished") : recap.tasks ? String(recap.tasks) + " tasks finished" : String("No task finished"));
  put(recapWait, recap.waiting.length() ? "Needs you: " + ascii(recap.waiting) : String("Nothing is waiting for you"));
  lv_obj_set_style_text_color(recapWait, recap.waiting.length() ? C_YELLOW : C_GREEN, 0);
  String limit = recap.now >= 0 ? "Session limit " + String(recap.now) + "%" : String("");
  put(recapLimit, limit);
  put(recapTitle, "Away " + shortSpan(recap.minutes * 60L));
  show(recapBox, true);
}

static bool recapDue() { return recap.number && recap.number != recap.seen && lv_obj_has_flag(recapBox, LV_OBJ_FLAG_HIDDEN); }

// ---------------------------------------------------------------- updating the screens

static void updateStatus() {
  lv_color_t accent = stateColour(state);
  lv_obj_set_style_bg_color(glow, accent, 0);
  lv_obj_set_style_text_color(titleLabel, accent, 0);
  lv_obj_set_style_bg_color(activity, accent, 0);
  {  // the biggest type the title fits in
    const lv_font_t *sizes[] = {&lv_font_montserrat_32, &lv_font_montserrat_28, &lv_font_montserrat_24, &lv_font_montserrat_20};
    const lv_font_t *pick = sizes[3];
    String t = ascii(title);
    for (const lv_font_t *f : sizes) {
      lv_point_t sz;
      lv_txt_get_size(&sz, t.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      if (sz.x <= lv_obj_get_width(titleLabel)) {
        pick = f;
        break;
      }
    }
    if (lv_obj_get_style_text_font(titleLabel, 0) != pick) lv_obj_set_style_text_font(titleLabel, pick, 0);
  }
  put(titleLabel, ascii(title));
  put(detailLabel, ascii(detail));
  show(activity, busy());
  uint32_t secs = (millis() - stateSince) / 1000;
  char t[16];
  snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
  put(timeLabel, state == "sleep" ? String("") : String(t));
  for (int i = 0; i < 6; i++) {
    show(dots[i], i < sessions);
    lv_obj_set_style_bg_color(dots[i], accent, 0);
  }
  int lines = (lv_obj_get_height(detailLabel) + LINE - 1) / LINE;  // scroll long text a line at a time
  if (lines > DETAIL_LINES) {
    int step = (millis() - stateSince) / 1800 % (lines - DETAIL_LINES + 2);
    lv_obj_scroll_to_y(detailBox, min(lines - DETAIL_LINES, step) * LINE, LV_ANIM_ON);
  } else {
    lv_obj_scroll_to_y(detailBox, 0, LV_ANIM_OFF);
  }

  show(batLabel, bat.pct >= 0);
  if (bat.pct >= 0) {
    lv_color_t c = bat.charging ? C_YELLOW : bat.pct < 20 ? C_RED : C_MUTED;
    lv_obj_set_style_text_color(batLabel, c, 0);
    put(batLabel, String(LV_SYMBOL_CHARGE) + " " + String(bat.pct) + "%");
  }
  // Several sessions or agents: the list takes the place of the title and the details.
  bool list = rowCount >= 2;
  show(titleLabel, !list);
  show(detailBox, !list);
  show(timeLabel, !list);
  for (int i = 0; i < 6; i++) show(dots[i], !list && i < sessions);
  int first = list ? (millis() / 3500) % ((rowCount + ROWS_SHOWN - 1) / ROWS_SHOWN) * ROWS_SHOWN : 0;
  long since = (millis() - rowsAt) / 1000;
  for (int r = 0; r < MAX_ROWS; r++) {
    show(rowBox[r], list && r < rowCount && r >= first && r < first + ROWS_SHOWN);
    if (!list || r >= rowCount) continue;
    char t[16] = "";
    long sec = rowInfo[r].secs + since;
    if (!quiet(rowInfo[r].state) && rowInfo[r].state != "done") snprintf(t, sizeof(t), "%ld:%02ld", sec / 60, sec % 60);
    put(rowTime[r], t);
    lv_obj_align(rowTime[r], LV_ALIGN_TOP_RIGHT, -7, 4);
  }
  int idx = 1;
  for (int i = 0; i < ANIM_COUNT; i++)
    if (state == NAMES[i]) idx = i;
  int frame = millis() / (MASCOT_MS[idx] * 10) % MASCOT_FRAMES;
  if (critterShown != idx * MASCOT_FRAMES + frame) {
    critterShown = idx * MASCOT_FRAMES + frame;
    critterDsc.data = mascotData + (size_t)(idx * MASCOT_FRAMES + frame) * CR * CR * 3;
    lv_img_cache_invalidate_src(&critterDsc);
    lv_obj_invalidate(critter);
  }
}

static void updateMonitor() {
  bool fresh = pc.at && millis() - pc.at < 5000;
  for (int i = 0; i < 4; i++) show(monTile[i], fresh);
  show(noData, !fresh);
  if (!fresh) return;
  long freeMB[2] = {pc.ramFree, pc.diskFree}, totalMB[2] = {pc.ramTotal, pc.diskTotal};
  for (int i = 0; i < 4; i++) {
    int used;  // how full: the bar fills as things get worse
    String value, unit;
    lv_color_t c;
    if (i < 2) {
      int freePct = totalMB[i] ? (int)(100LL * freeMB[i] / totalMB[i]) : 0;
      used = 100 - freePct;
      c = freePct < 10 ? C_RED : freePct < 25 ? C_YELLOW : C_GREEN;
      float gb = freeMB[i] / 1024.0f;
      if (gb >= 1000) {
        value = String(gb / 1024.0f, 1);
        unit = "TB";
      } else {
        value = String(gb, gb < 10 ? 1 : 0);
        unit = "GB";
      }
    } else {
      int load = i == 2 ? pc.cpu : pc.gpu;
      used = max(load, 0);
      c = load >= 90 ? C_RED : load >= 70 ? C_YELLOW : C_BLUE;
      value = load >= 0 ? String(load) : String("--");
      unit = load >= 0 ? "%" : "";
    }
    put(monValue[i], value);
    put(monUnit[i], unit);
    lv_obj_update_layout(monValue[i]);  // the unit sits right after the number, on its baseline
    lv_obj_align_to(monUnit[i], monValue[i], LV_ALIGN_OUT_RIGHT_BOTTOM, BIG ? 4 : 2, BIG ? -8 : -5);
    lv_obj_set_style_text_color(monValue[i], c, 0);
    lv_obj_set_style_bg_color(monBar[i], c, LV_PART_INDICATOR);
    lv_bar_set_value(monBar[i], used, LV_ANIM_ON);
  }
}

static void updateStats() {
  int pct[2] = {usage.sPct, usage.wPct};
  for (int i = 0; i < 2; i++) {
    lv_color_t c = pct[i] >= 90 ? C_RED : pct[i] >= 75 ? C_YELLOW : C_BLUE;
    lv_obj_set_style_bg_color(useBar[i], c, LV_PART_INDICATOR);
    lv_bar_set_value(useBar[i], max(pct[i], 0), LV_ANIM_ON);
    put(usePct[i], pct[i] < 0 ? String("--") : String(pct[i]) + "%");
    lv_obj_set_style_text_color(usePct[i], pct[i] >= 90 ? C_RED : pct[i] >= 75 ? C_YELLOW : C_TEXT, 0);
    String d;
    if (pct[i] < 0) d = "no data yet";
    else if (i == 0) d = usage.sSecs > 0 ? "resets in " + shortSpan(usage.sSecs) : "";
    else d = fullIn >= 0 && fullIn < 7L * 86400 ? "full in " + shortSpan(fullIn) : usage.wWhen.length() ? usage.wWhen : "";
    put(useDetail[i], d);
  }
}

static void updateBluetooth() {
  if (!bleChanged && !pairingUntil) return;
  bleChanged = false;
  bool pairing = pairingOpen();
  put(btState, bleSecure ? "Connected" : passkey ? "Type this code" : pairing ? "Pairing..." : "Not connected");
  lv_obj_set_style_text_color(btState, bleSecure ? C_GREEN : passkey ? C_YELLOW : C_TEXT, 0);
  put(btCount, "Paired computers: " + String(NimBLEDevice::getNumBonds()) + (bleHasKey ? "" : "  (no key)"));
  char code[8] = "";
  if (passkey) snprintf(code, sizeof(code), "%06lu", (unsigned long)passkey);
  put(btCode, code);
  show(btCode, passkey != 0);
  show(btState, !passkey);
  show(btCount, !passkey);
  put(btHelp, passkey ? String("") : pairing ? "Computer: Bluetooth settings, Add device, " + String(bleName)
              : !bleHasKey ? String("Press Pair, then add it\non the computer")
                           : String("On the PC run:\nsetup.py ble-pair"));
}

// ---------------------------------------------------------------- screensaver (live scenes)

static void showTag(const String &s) {
  put(saverTagLabel, s);
  show(saverHint, false);
  lv_obj_set_height(saverTag, 30);
  lv_obj_set_y(saverTag, H - 33);
  show(saverTag, true);
  tagUntil = millis() + 1800;
}

static String choiceName(int c) {
  return c == ZEN_ID ? String("Zen garden") : c >= 0 ? "Scene " + String(c + 1) + " of " + String(saverCount) : String("All scenes");
}

static LGFX_Sprite *liveCanvas() {  // 160x80, made the first time the screensaver is shown
  if (!zenCanvas) {
    zenCanvas = new LGFX_Sprite(&lcd);
    zenCanvas->setColorDepth(16);
    zenCanvas->setPsram(BIG);
    if (!zenCanvas->createSprite(W, H)) {
      delete zenCanvas;
      zenCanvas = nullptr;
    }
  }
  return zenCanvas;
}

static void showCanvas() {
  memcpy(saverBuf, zenCanvas->getBuffer(), W * H * 2);  // the sprite already holds the bytes in LVGL's order
  lv_img_cache_invalidate_src(&saverDsc);
  lv_obj_invalidate(saverImg);
}

static bool paintZen() {
  if (!zenReady() || !liveCanvas()) return false;
  zenTick();
  drawZen(*zenCanvas);
  closeSaver();
  showCanvas();
  return true;
}

static bool paintSaver() {
  static uint32_t lastDrawn = 0;
  if (!saverBuf) return false;
  if (saverChoice == ZEN_ID && paintZen()) return true;
  if (!liveCanvas()) return false;
  int kept = saverChoice >= 0 && saverChoice < saverCount ? saverChoice : -1;
  int want = kept >= 0 ? kept : saverScene < 0 || millis() - sceneStart >= SCENE_TIME ? saverNext++ % saverCount : saverScene;
  if (want != saverScene) {
    saverScene = want;
    saverFrame = -1;
    sceneStart = millis();
  }
  if (saverFrame >= 0 && millis() - lastDrawn < 60) return true;  // about 16 pictures a second
  lastDrawn = millis();
  saverFrame = 0;
  drawScene(*zenCanvas, saverScene, millis() - sceneStart);
  showCanvas();
  return true;
}

static void updateSaver() {
  bool wanted = (page == PG_SAVER || saverShowing) && !q.active && lv_obj_has_flag(recapBox, LV_OBJ_FLAG_HIDDEN);
  bool ok = wanted && paintSaver();
  show(saverImg, ok);
  show(saverNone, wanted && !ok && page == PG_SAVER);
  if (!wanted) {
    closeSaver();
    if (zen.sand) zenFree();  // the sand is only kept while the zen garden is on show
  }
  if (tagUntil && (millis() > tagUntil || page != PG_SAVER)) {
    tagUntil = 0;
    show(saverTag, false);
  }
}

// ---------------------------------------------------------------- "More": settings

static const int LEVELS[] = {40, 110, 255};  // backlight duty for low, medium, high

static void applyBrightness() {
  int duty = LEVELS[brightness % 3];
  ledcWrite(0, duty);
}

static String saverName() {
  return saverChoice == ZEN_ID ? String("Zen garden") : saverChoice < 0 || saverChoice >= saverCount ? String("All scenes") : "Scene " + String(saverChoice + 1) + " of " + String(saverCount);
}

static String batteryLine() {
  String v = String(bat.mv / 1000.0f, 2) + " V";
  if (bat.usb) return bat.lastPct >= 0 ? String("USB - est., press when the light is off") : String("USB power");
  if (bat.pct < 0) return v + "  -  no battery";
  return v + "  -  on battery";
}

static void updateMore() {
  static int shown = -1;
  const char *brightNames[] = {"Low", "Mid", "High"};
  (void)brightNames;
  for (int i = 0; i < MORE_ROWS; i++) {
    lv_obj_set_style_border_opa(moreCard[i], i == moreSel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(moreCard[i], i == moreSel ? C_TRACK : C_CARD, 0);
  }
  put(moreSub[R_SAVER], saverName());
  put(moreSub[R_BLUETOOTH], bleSecure ? String("Connected") : pairingOpen() ? String("Pairing...") : "Paired: " + String(NimBLEDevice::getNumBonds()));
  put(moreSub[R_BRIGHT], portrait ? "" : "For the night");
  for (int k = 0; k < 3; k++) {
    lv_obj_set_style_bg_color(moreSeg[k], k == brightness ? C_CLAY : C_TRACK, 0);
    lv_obj_set_style_text_color(moreSegLabel[k], k == brightness ? lv_color_black() : C_TEXT, 0);
  }
  put(moreSub[R_BATTERY], batteryLine());
  put(moreRight[R_BATTERY], bat.pct >= 0 ? String(bat.pct) + "%" : String("--"));
  put(moreSub[R_DIMBAT], portrait ? "Idle: screen off" : "On battery: screen off when idle");
  if (batSaver) lv_obj_add_state(moreSwitch, LV_STATE_CHECKED);
  else lv_obj_clear_state(moreSwitch, LV_STATE_CHECKED);
  put(moreSub[R_TURN], String(portrait ? "Portrait" : "Landscape") + "  -  restarts");
  put(moreSub[R_OFF], offArmedAt && millis() - offArmedAt < 4000 ? String("Press again to confirm") : String("Reset button turns it on"));
  lv_obj_set_style_text_color(moreSub[R_OFF], offArmedAt && millis() - offArmedAt < 4000 ? C_RED : C_MUTED, 0);
  put(moreSub[R_BACK], "");
  if (shown != moreSel) {
    shown = moreSel;
    lv_obj_scroll_to_view(moreCard[moreSel], LV_ANIM_ON);
  }
}

// Screensaver preview: the choices in turn are all scenes, each scene, then the zen garden.
static int nextChoice(int c) {
  if (c < 0) return 0;
  if (c == ZEN_ID) return -1;
  return c + 1 >= saverCount ? ZEN_ID : c + 1;
}

static void showChoice() {
  closeSaver();
  put(saverTagLabel, choiceName(saverChoice));
  lv_label_set_text(saverHint, "KEY: next     BOOT: keep");
  show(saverHint, true);
  lv_obj_set_height(saverTag, 52);
  lv_obj_set_y(saverTag, H - 55);
  show(saverTag, true);
  tagUntil = millis() + 3600000UL;
}

static void openChoice() {
  saverChoosing = true;
  setPage(PG_SAVER);
  showChoice();
}

static void closeChoice(bool keep) {
  saverChoosing = false;
  if (keep) prefs.putChar("saver", saverChoice);
  else saverChoice = prefs.getChar("saver", -1);
  show(saverHint, false);
  lv_obj_set_height(saverTag, 30);
  lv_obj_set_y(saverTag, H - 33);
  tagUntil = millis();
  closeSaver();
  setPage(PG_MORE);
}

// Power off: the screen, its power and Bluetooth go off and the chip sleeps until the reset button is pressed.
static void powerOff() {
  ledcWrite(0, 0);
  lv_obj_t *dark = lv_obj_create(lv_layer_top());
  lv_obj_set_size(dark, W, H);
  lv_obj_set_style_bg_color(dark, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(dark, LV_OPA_COVER, 0);
  lv_timer_handler();
  delay(100);
  NimBLEDevice::deinit(true);
  pinMode(15, OUTPUT);
  digitalWrite(15, LOW);  // power to the screen
  gpio_hold_en(GPIO_NUM_15);
  gpio_deep_sleep_hold_en();
  esp_deep_sleep_start();
}

// The second button: do what the highlighted row says.
static void moreActivate() {
  switch (moreSel) {
    case R_SAVER:
      openChoice();
      return;
    case R_BLUETOOTH:
      btSel = 0;
      bleChanged = true;
      setPage(PG_BLUETOOTH);
      return;
    case R_BRIGHT:
      brightness = (brightness + 1) % 3;
      prefs.putUChar("bri", brightness);
      applyBrightness();
      break;
    case R_BATTERY:  // on USB: the charger light is off, so the battery is full (nothing else tells us)
      if (bat.usb && bat.lastPct >= 0) {
        bat.lastPct = bat.pct = 100;
        prefs.putChar("batpct", 100);
      }
      break;
    case R_DIMBAT:
      batSaver = !batSaver;
      prefs.putBool("batsave", batSaver);
      applyBrightness();
      break;
    case R_TURN:  // the next of the four ways up; the layouts are built for one, so start again
      prefs.putUChar("rot", (rotation + 1) & 3);
      delay(100);
      ESP.restart();
      break;
    case R_OFF:
      if (offArmedAt && millis() - offArmedAt < 4000) powerOff();
      offArmedAt = millis();
      break;
    default:
      setPage(PG_STATUS);
      return;
  }
  updateMore();
}

// The Bluetooth page: three buttons along the bottom.
static void updateBtButtons() {
  for (int i = 0; i < 3; i++) {
    lv_obj_set_style_bg_color(btBtn[i], i == btSel ? C_CLAY : C_TRACK, 0);
    lv_obj_set_style_text_color(btBtnLabel[i], i == btSel ? lv_color_black() : C_TEXT, 0);
  }
}

static void btActivate() {
  if (btSel == 0) {
    pairingUntil = millis() + PAIRING_TIME;
  } else if (btSel == 1) {
    bleForget();
  } else {
    moreSel = 0;  // back on More with the highlight at the top
    setPage(PG_MORE);
    return;
  }
  bleChanged = true;
}

// ---------------------------------------------------------------- button

// Two buttons. On the pages: BOOT = next page (hold 1.5 s on an empty garden = plant the first seed), the other one =
// previous page. On "More": KEY moves down the list, BOOT changes the highlighted setting. A tap first
// closes a card, the summary or the screensaver. Pairing can also be started from the PC.
struct Btn {
  int pin;
  bool last, stable, longDone;
  uint32_t changed, pressedAt;
};

// 1 = a tap, 2 = a hold of 1.5 s (once); `held` is how long it has been down, in ms
static int pollButton(Btn &b, uint32_t &held) {
  bool raw = digitalRead(b.pin) == LOW;
  uint32_t now = millis();
  if (raw != b.last) {
    b.last = raw;
    b.changed = now;
  }
  bool edge = false;
  if (now - b.changed > 25 && raw != b.stable) {
    b.stable = raw;
    edge = true;
  }
  if (edge && b.stable) {
    b.pressedAt = now;
    b.longDone = false;
  }
  held = b.stable && b.pressedAt && !b.longDone ? now - b.pressedAt : 0;
  if (held > 1500) {
    b.longDone = true;
    return 2;
  }
  if (edge && !b.stable && b.pressedAt && !b.longDone) return 1;
  return 0;
}

static bool dismissed() {  // the first tap only closes what is in the way
  quietSince = millis();
  if (lowBox && !lv_obj_has_flag(lowBox, LV_OBJ_FLAG_HIDDEN)) {
    show(lowBox, false);
  } else if (q.active) {
    hideQuestion();
  } else if (recapDue()) {
    openRecap();  // the first tap after being away shows the summary
  } else if (!lv_obj_has_flag(recapBox, LV_OBJ_FLAG_HIDDEN)) {
    show(recapBox, false);
  } else if (saverShowing) {
    saverShowing = false;
  } else {
    return false;
  }
  return true;
}

static int cyclePos(int p) {
  for (int i = 0; i < CYCLE_LEN; i++)
    if (CYCLE[i] == p) return i;
  return 0;
}

static void handleButton() {
  static Btn bootBtn = {BUTTON}, keyBtn = {BUTTON2};
  uint32_t held, held2;
  int e = pollButton(bootBtn, held), e2 = pollButton(keyBtn, held2);
  if (e == 2 && page == PG_GARDEN && !garden.planted && today) plantSeed();
  gardenHold = page == PG_GARDEN && !garden.planted ? held : 0;
  if ((e || e2) && ecoSleep) {  // the first press only wakes the screen
    quietSince = millis();
    return;
  }
  if ((e != 1 && e2 != 1) || dismissed()) return;
  if (page == PG_SAVER && saverChoosing) {  // KEY: the next choice, BOOT: keep this one
    if (e2 == 1) {
      saverChoice = nextChoice(saverChoice);
      showChoice();
    } else {
      closeChoice(true);
    }
  } else if (page == PG_BLUETOOTH) {  // KEY: the next button, BOOT: press it
    if (e2 == 1) btSel = (btSel + 1) % 3;
    else btActivate();
    updateBtButtons();
  } else if (page == PG_MORE) {  // KEY: the next line, BOOT: act on it
    if (e2 == 1) {
      moreSel = (moreSel + 1) % MORE_ROWS;
      offArmedAt = 0;
    }
    else moreActivate();
    if (page == PG_MORE) updateMore();
  } else if (e == 1) {
    setPage(CYCLE[(cyclePos(page) + 1) % CYCLE_LEN]);
  } else {
    setPage(CYCLE[(cyclePos(page) + CYCLE_LEN - 1) % CYCLE_LEN]);
  }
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
  bool kit = name.startsWith("kit/");  // "kit/..." is the copy of the project that travels with the card
  if (!sdOk || size <= 0 || size > 8000000 || (!kit && name.indexOf('/') >= 0) || name.indexOf("..") >= 0) {
    Serial.println("ERR refused");
    return;
  }
  closeSaver();
  String path = (kit ? "/" : "/anim/") + name;
  for (int i = path.indexOf('/', 1); i > 0; i = path.indexOf('/', i + 1)) SD_MMC.mkdir(path.substring(0, i));
  File f = SD_MMC.open(path, FILE_WRITE);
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
  File check = SD_MMC.open(path);  // the last block is only written at close: confirm it arrived
  bool complete = check && (long)check.size() == size;
  if (check) check.close();
  Serial.println(complete ? "OK" : "ERR size");
}

static uint16_t *shot;  // PSRAM;  // what was last sent to the screen, in the order of the panel (byte-swapped)
static void dumpShot() {
  Serial.printf("SHOT %d %d\n", W, H);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) Serial.printf("%04x", (unsigned)__builtin_bswap16(shot[y * W + x]));
    Serial.println();
  }
}
static void dumpCanvas() {
  Serial.printf("SHOT %d %d\n", W, H);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) Serial.printf("%04x", (unsigned)canvas.readPixel(x, y));
    Serial.println();
  }
}

static void paintGardenNow() { paintGarden(garden, today, hourNow, gardenHold); }

static void handleLine(const String &line, bool wireless) {
  String p[12];
  int n = split(line, p, 12);
  // Files, screenshots and the key are for the cable only.
  if (wireless && (p[0] == "KEY" || p[0] == "PUT" || p[0] == "SHOT" || p[0] == "PEEK" || p[0] == "LETTER" || p[0] == "SAVER" || p[0] == "ZEN" || p[0] == "PAIR" || p[0] == "FORGET" || p[0] == "ROT")) return;
  if (p[0] == "ENROLL") {
    if (wireless) bleEnroll();
  } else if (p[0] == "AUTH" && n >= 2) {
    if (wireless && bleHasKey) bleSend("AUTH\t" + sign("A|" + p[1]));
  } else if (p[0] == "KEY" && n >= 2) {
    bool ok = bleSetKey(p[1]);
    Serial.printf("KEY\t%s\t%s\n", ok ? "ok" : "bad", NimBLEDevice::getAddress().toString().c_str());
  } else if (p[0] == "?") {
    int count = 0;
    for (auto &a : anims) count += a.data != nullptr;
    lv_mem_monitor_t pool;
    lv_mem_monitor(&pool);
    char hello[160];
    snprintf(hello, sizeof(hello), "HELLO companion 1 %d %d up=%lus reset=%d board=%s ui=lvgl heap=%u pool=%u", sdOk, count,
             (unsigned long)(millis() / 1000), (int)esp_reset_reason(), BOARD, (unsigned)ESP.getFreeHeap(), (unsigned)pool.free_size);
    if (wireless) bleSend(hello);
    else Serial.println(hello);
  } else if (p[0] == "S" && n >= 5) {
    if (p[1] != state || p[2] != title || p[3] != detail) stateSince = millis();
    // Whatever you are looking at stays, unless Claude needs you.
    if (p[1] != state && (page == PG_STATS || (p[1] == "ask" && page != PG_STATUS))) setPage(PG_STATUS);
    if (!quiet(state) && quiet(p[1])) quietSince = millis();
    if (!quiet(p[1])) saverShowing = false;
    state = p[1];
    title = p[2];
    detail = p[3];
    sessions = p[4].toInt();
  } else if (p[0] == "M") {
    String m[10];
    if (split(line, m, 10) == 10) {
      pc.ramFree = m[1].toInt();
      pc.ramTotal = m[2].toInt();
      pc.diskFree = m[3].toInt();
      pc.diskTotal = m[4].toInt();
      pc.cpu = m[5].toInt();
      pc.gpu = m[6].toInt();
      pc.temp = m[7].toInt();
      pc.down = m[8].toInt();
      pc.up = m[9].toInt();
      pc.at = millis();
    }
  } else if (p[0] == "U" && n >= 12) {
    usage.sPct = p[1].toInt();
    usage.sSecs = p[2].toInt();
    usage.wPct = p[3].toInt();
    usage.wWhen = p[4];
  } else if (p[0] == "A") {  // sessions and subagents: depth, state, name, activity, seconds (split by 0x1F)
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
      int r = rowCount++, indent = part[0] == "1" ? 12 : 0;
      int full = portrait ? W - 6 : W - 158, rw = full - indent;
      lv_obj_set_x(rowBox[r], (portrait ? 3 : 156) + indent);
      lv_obj_set_width(rowBox[r], rw);
      lv_obj_set_style_bg_color(rowDot[r], stateColour(part[1]), 0);
      lv_obj_set_width(rowName[r], rw - 28 - 44 - indent);
      lv_obj_set_height(rowName[r], 19);  // a fixed height, or the dots mode wraps instead
      lv_label_set_long_mode(rowName[r], LV_LABEL_LONG_DOT);
      lv_obj_set_width(rowWhat[r], rw - 28 - indent);
      lv_obj_set_height(rowWhat[r], 16);
      put(rowName[r], ascii(part[2]));
      put(rowWhat[r], ascii(part[3]));
      rowInfo[r].state = part[1];
      rowInfo[r].secs = part[4].toInt();
    }
  } else if (p[0] == "F" && n >= 3) {
    fullAt = p[1];
    fullIn = p[2].toInt();
  } else if (p[0] == "R" && n >= 5) {
    workMin = p[1].toInt();
    waitMin = p[2].toInt();
    if (p[3] != dayStrip || p[4].toInt() != daySlot) {
      dayStrip = p[3];
      daySlot = p[4].toInt();
    }
  } else if (p[0] == "W" && n >= 2) {
    recap.number = strtoul(p[1].c_str(), NULL, 10);
    if (n >= 8) {
      recap.minutes = p[2].toInt();
      recap.tasks = p[3].toInt();
      recap.projects = p[4];
      recap.waiting = p[5];
      recap.before = p[6].toInt();
      recap.now = p[7].toInt();
    }
  } else if (p[0] == "G" && n >= 4) {
    gardenDate(p[1].toInt(), p[2].toInt(), p[3] == "1");
  } else if (p[0] == "PEEK" && n >= 6) {  // a pretend garden: saves nothing
    Garden pretend;
    pretend.planted = p[1].toInt() ? 1 : 0;
    pretend.days = p[1].toInt();
    pretend.trees = p[5].toInt();
    canvas.fillScreen(TFT_BLACK);
    paintGarden(pretend, 20270000 + p[2].toInt() * 100 + p[3].toInt(), p[4].toInt(), 0);
    dumpCanvas();
  } else if (p[0] == "LETTER") {
    Serial.print(LETTER);
  } else if (p[0] == "PAGE?") {
    tell(String("V\t") + PAGE_NAME[page]);
  } else if (p[0] == "PAGE" && n >= 2) {
    setPage(p[1].toInt());
  } else if (p[0] == "T" && n >= 5) {
    cDone = p[1].toInt();
    cTools = p[2].toInt();
    cAllow = p[3].toInt();
    cDeny = p[4].toInt();
  } else if (p[0] == "P" && n >= 6) {
    askQuestion(p[1], p[2], p[3]);
  } else if (p[0] == "X" && n >= 2) {
    if (q.active && q.id == p[1]) {
      hideQuestion();
    }
  } else if (p[0] == "PUT" && n >= 3) {
    receiveFile(p[1], p[2].toInt());
  } else if (p[0] == "RELOAD") {
    Serial.printf("OK %d\n", loadAnims());
  } else if (p[0] == "SHOT") {
    lv_obj_invalidate(lv_scr_act());
    lv_timer_handler();
    lv_refr_now(NULL);
    dumpShot();
  } else if (p[0] == "ROT" && n >= 2) {  // ROT 0..3: the way up (0 and 2 upright, 1 and 3 on its side); saved, then restarts
    prefs.putUChar("rot", p[1].toInt() & 3);
    Serial.println("ROT\tok");
    Serial.flush();
    delay(100);
    ESP.restart();
  } else if (p[0] == "PAIR") {  // opens pairing for two minutes and shows the code; ble-pair on the PC sends this
    pairingUntil = millis() + PAIRING_TIME;
    bleChanged = true;
    setPage(PG_BLUETOOTH);
    Serial.println("PAIR\tok");
  } else if (p[0] == "FORGET") {  // forgets every paired computer and the key
    bleForget();
    bleChanged = true;
    Serial.printf("FORGET\tok\t%s\n", NimBLEDevice::getAddress().toString().c_str());
  } else if (p[0] == "SAVER" && n >= 2) {  // SAVER choice (-1 all, 0.. a scene, 100 zen): setup.py saver. Changes the saved choice.
    saverChoice = p[1].toInt();
    prefs.putChar("saver", saverChoice);
    closeSaver();
    setPage(PG_SAVER);
    showTag(choiceName(saverChoice));
  } else if (p[0] == "ZEN" && n >= 3) {  // for tests: ZEN seconds rocks. Replaces the saved zen garden.
    if (zenReady()) {
      zenPlan(p[2].toInt());
      for (long i = p[1].toInt() * 20L; i > 0; i--) zenStep(0.05f);
      zenSave();
      Serial.printf("ZEN phase=%d rocks=%d/%d stroke=%d/%d heap=%u\n", (int)zen.phase, zen.placed, zen.rockCount, zen.stroke,
                    zen.strokeCount, (unsigned)ESP.getFreeHeap());
    }
  } else if (p[0] == "ECO" && n >= 3) {  // for tests: ECO on seconds (not saved)
    batSaver = p[1].toInt();
    ECO_AFTER = p[2].toInt() * 1000UL;
    Serial.println("ECO\tok");
  } else if (p[0] == "BATSIM" && n >= 3) {  // BATSIM mv charging (0 mv ends it)
    bat.simulated = p[1].toInt() > 0;
    if (bat.simulated) {
      bat.mv = p[1].toInt();
      bat.pct = batPercent(bat.mv);
      bat.usb = bat.mv > 4500;
      bat.charging = p[2].toInt();
    } else {
      bat.sampled = 0;
    }
  } else if (p[0] == "GPIOSCAN") {  // for finding the charger LED: free pins read with a pull-up, a pull-down and floating
    const int pins[] = {1, 2, 3, 10, 11, 12, 13, 21, 43, 44};
    for (int pin : pins) {
      pinMode(pin, INPUT_PULLUP);
      delay(5);
      int up = digitalRead(pin);
      pinMode(pin, INPUT_PULLDOWN);
      delay(5);
      int down = digitalRead(pin);
      pinMode(pin, INPUT);
      delay(5);
      Serial.printf("GPIO%d\tup=%d\tdown=%d\tfloat=%d\n", pin, up, down, digitalRead(pin));
    }
    Serial.println("GPIOSCAN\tok");
  } else if (p[0] == "BATRAW") {  // for tuning: the pin read at each attenuation
    const adc_attenuation_t at[] = {ADC_0db, ADC_2_5db, ADC_6db, ADC_11db};
    for (auto t : at) {
      analogSetPinAttenuation(4, t);
      long raw = 0, mv = 0;
      for (int i = 0; i < 16; i++) {
        raw += analogRead(4);
        mv += analogReadMilliVolts(4);
      }
      Serial.printf("BATRAW\tatten=%d\traw=%ld\tpin_mv=%ld\n", (int)t, raw / 16, mv / 16);
    }
    analogSetPinAttenuation(4, ADC_11db);
  } else if (p[0] == "BAT") {
    Serial.printf("BAT\t%d\t%d\t%d\n", bat.mv, bat.pct, bat.charging);
  } else if (p[0] == "TAP") {  // as if the button had been tapped (for screenshots)
    if (recapDue()) openRecap();
    else show(recapBox, false);
  }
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
    if (q.active) hideQuestion();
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

static void flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *pixels) {
  int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
  for (int j = 0; j < h; j++) memcpy(&shot[(a->y1 + j) * W + a->x1], (uint16_t *)pixels + j * w, w * 2);
  lcd.pushImage(a->x1, a->y1, w, h, (const lgfx::swap565_t *)pixels);
  lv_disp_flush_ready(drv);
}

void setup() {
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);
  Serial.setTimeout(2000);
  Serial.setTxTimeoutMs(50);
  pinMode(BUTTON, INPUT_PULLUP);
#ifdef BOARD_TDISPLAY
  pinMode(BUTTON2, INPUT_PULLUP);
  gpio_hold_dis(GPIO_NUM_15);  // after a power off the reset button starts here, with the pin still held
  gpio_deep_sleep_hold_dis();
  pinMode(15, OUTPUT);  // power to the screen and the backlight
  digitalWrite(15, HIGH);
  ledcSetup(0, 5000, 8);  // the backlight is dimmed with PWM
  ledcAttachPin(38, 0);
  ledcWrite(0, 255);
#endif

  prefs.begin("companion");
  bat.lastPct = prefs.getChar("batpct", -1);
  brightness = prefs.getUChar("bri", 1) % 3;
  batSaver = prefs.getBool("batsave", false);
  applyBrightness();
  rotation = prefs.getUChar("rot", DEFAULT_ROT) & 3;
  portrait = !(rotation & 1);
  W = BIG ? (portrait ? 170 : 320) : portrait ? 80 : 160;
  H = BIG ? (portrait ? 320 : 170) : portrait ? 160 : 80;
  if (BIG) LINE = lv_font_get_line_height(&lv_font_montserrat_20);
  DETAIL_LINES = BIG ? (portrait ? 4 : 3) : portrait ? 4 : 3;
  ASK_LINES = BIG ? (portrait ? 10 : 4) : portrait ? 10 : 3;
  DETAIL_H = DETAIL_LINES * LINE;
  ASK_H = ASK_LINES * LINE;
  ZZ = BIG ? 2 : 1;
  ZEN_W = W / ZZ;
  ZEN_H = H / ZZ;
  lcd.init();
  lcd.setRotation(rotation);
  lcd.fillScreen(TFT_BLACK);
  canvas.setColorDepth(16);
  canvas.setPsram(BIG);
  canvas.createSprite(W, H);
  saverBuf = (uint16_t *)ps_malloc(W * H * 2);
  shot = (uint16_t *)ps_malloc(W * H * 2);

  lv_init();
  static lv_color_t draw[BIG ? 320 * 42 : PIXELS];  // the big screen is drawn in strips
  static lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer, draw, NULL, BIG ? 320 * 42 : W * H);
  static lv_disp_drv_t display;
  lv_disp_drv_init(&display);
  display.hor_res = W;
  display.ver_res = H;
  display.flush_cb = flush;
  display.draw_buf = &buffer;
  lv_disp_t *disp = lv_disp_drv_register(&display);
  lv_theme_default_init(disp, C_CLAY, C_BLUE, true, &lv_font_montserrat_12);

  bleNameSet();
  buildUi();
  // 4-bit SD bus: CLK, CMD, D0, D1, D2, D3. Never format a card that fails to mount.
#ifndef BOARD_TDISPLAY
  SD_MMC.setPins(17, 18, 16, 15, 48, 47);
#endif
  mountSd();
  loadAnims();
  loadGarden();
  saverChoice = prefs.getChar("saver", -1);
  bleBegin();
  stateSince = quietSince = millis();
}

void loop() {
  handleSerial();
  handleBle();
  handleButton();
  batSample();
  uint32_t now = millis();
  if (q.active && now - q.start >= ASK_SHOWN) hideQuestion();

  // Eco mode: unplugged and idle for a minute, the screen goes off and the processor slows down; Bluetooth still
  // listens, and anything from Claude, a button, or a cable wakes it.
  bool wantEco = batSaver && !bat.usb && bat.pct >= 0 && !q.active && (!lowShownAt || now - lowShownAt > 8000) && quiet(state) && now - quietSince > ECO_AFTER;
  if (wantEco != ecoSleep) {
    ecoSleep = wantEco;
    setCpuFrequencyMhz(ecoSleep ? 80 : 240);
    if (ecoSleep) ledcWrite(0, 0);
    else applyBrightness();
    lv_obj_invalidate(lv_scr_act());
  }
  if (ecoSleep) {
    delay(40);
    return;
  }

  static uint32_t lastMount = 0;
  if (!sdOk && now - lastMount > 5000) {
    lastMount = now;
    mountSd();
    if (sdOk) {
      loadAnims();
      loadGarden();
    }
  }

  static uint32_t lastUi = 0;
  if (now - lastUi >= 50) {
    lastUi = now;
    if (q.active) {
      uint32_t elapsed = now - q.start;
      lv_obj_set_style_bg_color(lv_obj_get_child(ask, 0), (now / 300) % 2 ? C_YELLOW : lv_color_hex(0xE0B020), 0);
      lv_obj_t *clip = lv_obj_get_parent(askText);
      int lines = (lv_obj_get_height(askText) + LINE - 1) / LINE;
      if (lines > ASK_LINES) lv_obj_scroll_to_y(clip, min<int>(lines - ASK_LINES, elapsed / 1500 % (lines - ASK_LINES + 1)) * LINE, LV_ANIM_ON);
    }
    // At 10% or less, on the battery: say so now, then again every two minutes until it is charged.
    bool lowNow = bat.pct >= 0 && bat.pct <= 10 && !bat.usb;
    bool lowOn = lowBox && !lv_obj_has_flag(lowBox, LV_OBJ_FLAG_HIDDEN);
    if (lowBox && lowNow && !lowOn && (!lowAt || now - lowAt > 120000)) {
      lowAt = lowShownAt = now;
      show(lowBox, true);
    } else if (lowOn && (!lowNow || now - lowShownAt > 8000)) {
      show(lowBox, false);
    }
    if (!q.active && quiet(state) && now - quietSince > SAVER_AFTER && page != PG_SAVER) saverShowing = true;
    if (page == PG_STATUS) updateStatus();
    if (page == PG_MONITOR) updateMonitor();
    if (page == PG_STATS) updateStats();
    if (page == PG_BLUETOOTH) {
      updateBluetooth();
      updateBtButtons();
    }
    if (page == PG_MORE) updateMore();
    if (page == PG_GARDEN) {
      paintGardenNow();
      lv_obj_invalidate(gardenImg);
    }
    updateSaver();
  }
  lv_timer_handler();
  delay(4);
}
