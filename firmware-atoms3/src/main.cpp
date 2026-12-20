// Claude Code companion for the M5Stack AtomS3: a 128x128 screen with one button (the screen itself), a motion
// sensor and no battery. LVGL interface, Bluetooth, garden.
//
// Same serial protocol as the other boards (see firmware-s3lcd147 and firmware-round), over the chip's own USB:
//   ?   S state title detail sessions   T ...   P id tool text allowable seconds   X id   A rows   M ... (PC monitor)
//   U ... (usage)   F fullAt secs   W number [...]   G date hour visited   PAGE n | PAGE? | SHOT | PEEK | SCENE | LETTER
//   AUTH nonce | KEY hex | PAIR | FORGET | SAVER n | ROT n | BTN click|double|hold | TILT?
// It answers permission questions: a click is Deny, a hold is Allow. A hold on the first page stops Claude.
//
// The button: click = next page, double click = previous page, hold = act. Shake it to wake it, turn it face down to
// make it sleep. The screensaver comes by itself, only while Claude is idle.
#include <Arduino.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <Wire.h>
#define SD_MMC LittleFS  // the garden lives in the chip's own flash (there is no card slot)
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lvgl.h>

#include "../../firmware/src/letter.h"

// GC9107 128x128 on SPI, three wires (the panel's memory is 128x160: the picture starts 32 rows down).
class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_GC9107 panel;
  lgfx::Bus_SPI bus;

 public:
  Panel() {
    auto b = bus.config();
    b.spi_host = SPI3_HOST;
    b.spi_mode = 0;
    b.freq_write = 40000000;
    b.freq_read = 16000000;
    b.spi_3wire = true;
    b.use_lock = true;
    b.dma_channel = SPI_DMA_CH_AUTO;
    b.pin_sclk = 17;
    b.pin_mosi = 21;
    b.pin_miso = -1;
    b.pin_dc = 33;
    bus.config(b);
    panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 15;
    p.pin_rst = 34;
    p.panel_width = 128;
    p.panel_height = 128;
    p.offset_x = 0;
    p.offset_y = 32;
    p.readable = false;
    p.invert = false;
    p.rgb_order = false;
    panel.config(p);
    setPanel(&panel);
  }
};

static const int W = 128, H = 128, STRIP = 24;
static const int BUTTON = 41, PIN_BACKLIGHT = 16, IMU_SDA = 38, IMU_SCL = 39, IMU_ADDR = 0x68;
static const char *BOARD = "atoms3";
static const bool portrait = false;  // shared files ask; a square screen is neither
static Panel lcd;
static LGFX_Sprite canvas(&lcd);  // the garden and the screensavers are drawn here, then shown by LVGL
static Preferences prefs;
static bool sdOk = false;
static uint8_t rotation = 0;  // 0..3, quarter turns
static bool imuOk = false;
extern const uint8_t mascotData[] asm("_binary_assets_mascot_bin_start");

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
static const uint8_t MASCOT_MS[] = {30, 22, 18, 11, 20, 15, 9, 15, 15, 13, 10, 14};  // per frame, in 10 ms, in NAMES order
static String state = "sleep", title = "zzz", detail = "waiting for Claude";
static int sessions = 0;
static uint32_t stateSince = 0, quietSince = 0;
// The pages in the order the button goes through them. The saver and Bluetooth pages are only reached from "More".
enum Page { PG_HOME, PG_LIST, PG_STATS, PG_MONITOR, PG_GARDEN, PG_MORE, PG_BLUETOOTH, PG_SAVER, PAGE_COUNT };
static const char *PAGE_NAME[] = {"status", "sessions", "stats", "monitor", "garden", "more", "bluetooth", "saver"};
static const int CYCLE[] = {PG_HOME, PG_LIST, PG_STATS, PG_MONITOR, PG_GARDEN, PG_MORE};
static const int CYCLE_LEN = sizeof(CYCLE) / sizeof(CYCLE[0]);
static int page = PG_HOME;

static struct {
  long ramFree = 0, ramTotal = 0, diskFree = 0, diskTotal = 0, down = 0, up = 0;
  int cpu = 0, gpu = -1, temp = -1;
  uint32_t at = 0;
} pc;
static struct {
  int sPct = -1, wPct = -1;
  long sSecs = -1;
  String wWhen;
} usage;
static long fullIn = -1;

static struct {  // what Claude is asking: a click denies, a hold allows
  bool active = false, allowable = false;
  String id;
  uint32_t start = 0, timeout = 20000;
} q;
static uint32_t gardenHold = 0, btnHeld = 0, flashUntil = 0, blankUntil = 0;
static lv_obj_t *blank;  // a black frame between pages: the panel changes faster from black than from another picture

static const uint32_t SAVER_AFTER = 30000, SCENE_TIME = 24000;
static const int ZEN_ID = 100;  // what is kept: -1 the scenes in turn, 0.. one of them, ZEN_ID the zen garden
static int saverChoice = -1, saverCount = 0, saverScene = -1, saverFrame = -1, saverNext = 0;
static uint32_t tagUntil = 0, sceneStart = 0;
static bool saverShowing = false, saverChoosing = false, shooting = false;
static bool faceDown = false, faceSleep = true;
static uint8_t brightness = 1;  // 0 low, 1 medium, 2 high
static const int LEVELS[] = {100, 170, 255};  // backlight duty

static String ascii(const String &s) {  // the fonts hold plain ASCII
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == 0x1F) out += '\n';
    else if ((uint8_t)c < 0x80 && (c >= ' ' || c == '\n')) out += c;
  }
  return out;
}

static String shortSpan(long secs) {  // 95 -> "1m", 8100 -> "2h15", 200000 -> "2d8h"
  if (secs >= 86400) return String(secs / 86400) + "d" + String(secs % 86400 / 3600) + "h";
  if (secs >= 3600) return String(secs / 3600) + "h" + String(secs % 3600 / 60 < 10 ? "0" : "") + String(secs % 3600 / 60);
  return String(max(secs / 60, 1L)) + "m";
}

static bool quiet(const String &s) { return s == "idle" || s == "sleep"; }
static bool busy() { return !quiet(state) && state != "done" && state != "oops"; }
static lv_color_t stateColour(const String &s) {
  if (s == "done") return C_GREEN;
  if (s == "oops") return C_RED;
  if (quiet(s)) return lv_color_hex(0x6B778C);
  if (s == "ask") return C_YELLOW;
  return C_BLUE;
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
  lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  return o;
}

// A label; with a width it is centred (or `align`) and cut with dots when longer.
static lv_obj_t *text(lv_obj_t *parent, int x, int y, const lv_font_t *font, lv_color_t colour, const char *s = "", int wide = 0,
                      lv_text_align_t align = LV_TEXT_ALIGN_CENTER) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_pos(l, x, y);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, colour, 0);
  if (wide) {
    lv_obj_set_size(l, wide, font->line_height);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(l, align, 0);
  }
  lv_label_set_text(l, s);
  return l;
}

static void put(lv_obj_t *label, const String &s) {  // only touch a label when it changes: every set_text redraws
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

// ---------------------------------------------------------------- the ring: a gauge that follows the square of the screen

// A path round the edge with rounded corners, from the top middle, clockwise; a second one drawn over it as far as `pct`.
static const int RING_INSET = 4, RING_R = 16, RING_WIDTH = 5, RING_MAX = 32;
struct Ring {
  lv_obj_t *track, *fill;
  lv_point_t part[RING_MAX];
  int shown = -1;
  uint32_t colour = 0;
};
static lv_point_t ringPts[RING_MAX];
static float ringAt[RING_MAX];  // length of the path up to each point
static int ringN = 0;
static float ringLen = 0;

static void ringBuild() {
  if (ringN) return;
  const int lo = RING_INSET, hi = W - 1 - RING_INSET, r = RING_R;
  auto add = [](int x, int y) {
    ringPts[ringN].x = x;
    ringPts[ringN].y = y;
    ringAt[ringN] = ringN ? ringAt[ringN - 1] + hypotf(x - ringPts[ringN - 1].x, y - ringPts[ringN - 1].y) : 0;
    ringN++;
  };
  const int cx[4] = {hi - r, hi - r, lo + r, lo + r}, cy[4] = {lo + r, hi - r, hi - r, lo + r};
  add(W / 2, lo);
  for (int c = 0; c < 4; c++)
    for (int s = 0; s <= 4; s++) {
      float a = (-90 + c * 90 + s * 22.5f) * DEG_TO_RAD;
      add(cx[c] + lroundf(r * cosf(a)), cy[c] + lroundf(r * sinf(a)));
    }
  add(W / 2, lo);
  ringLen = ringAt[ringN - 1];
}

static lv_obj_t *ringLine(lv_obj_t *parent, lv_color_t colour) {
  lv_obj_t *l = lv_line_create(parent);
  lv_obj_set_pos(l, 0, 0);
  lv_obj_set_style_line_width(l, RING_WIDTH, 0);
  lv_obj_set_style_line_rounded(l, true, 0);
  lv_obj_set_style_line_color(l, colour, 0);
  return l;
}

static void ringInit(Ring &g, lv_obj_t *parent) {
  ringBuild();
  g.track = ringLine(parent, C_TRACK);
  lv_line_set_points(g.track, ringPts, ringN);
  lv_obj_set_size(g.track, W, H);
  g.fill = ringLine(parent, C_BLUE);
  lv_obj_set_size(g.fill, W, H);
  show(g.fill, false);
}

// Fill the ring to `pct` in `colour` (0 shows only the track).
static void ringSet(Ring &g, int pct, lv_color_t colour) {
  pct = constrain(pct, 0, 100);
  if (pct == g.shown && g.colour == (uint32_t)colour.full) return;
  g.shown = pct;
  g.colour = colour.full;
  if (!pct) {
    show(g.fill, false);
    return;
  }
  float to = ringLen * pct / 100.0f;
  int n = 0;
  g.part[n++] = ringPts[0];
  for (int i = 1; i < ringN && n < RING_MAX; i++) {
    if (ringAt[i] <= to) {
      g.part[n++] = ringPts[i];
    } else {
      float k = (to - ringAt[i - 1]) / (ringAt[i] - ringAt[i - 1]);
      g.part[n].x = ringPts[i - 1].x + lroundf((ringPts[i].x - ringPts[i - 1].x) * k);
      g.part[n].y = ringPts[i - 1].y + lroundf((ringPts[i].y - ringPts[i - 1].y) * k);
      n++;
      break;
    }
  }
  lv_line_set_points(g.fill, g.part, n);
  lv_obj_set_style_line_color(g.fill, colour, 0);
  show(g.fill, true);
}

// ---------------------------------------------------------------- sessions and agents

static const int MAX_ROWS = 8, ROWS_SHOWN = 4;
static struct Row {
  int depth = 0;
  String state, name, what;
  long secs = 0;
} rows[MAX_ROWS];
static int rowCount = 0;
static uint32_t rowsAt = 0;

static String clockText(int r) {
  long s = rows[r].secs + (quiet(rows[r].state) || rows[r].state == "done" ? 0 : (millis() - rowsAt) / 1000);
  char t[16];
  snprintf(t, sizeof(t), "%ld:%02ld", s / 60, s % 60);
  return t;
}

// ---------------------------------------------------------------- the screens

static lv_obj_t *views[PAGE_COUNT];
static lv_obj_t *topLayer;  // question, answer flash, screensaver

// Home
static Ring homeRing;
static lv_obj_t *critter, *homeTitle, *homeSub, *homeDot[8];
static const int CR = 72;
static lv_color_t critterBuf[CR * CR];

// Sessions
static lv_obj_t *rowBox[ROWS_SHOWN], *rowDot[ROWS_SHOWN], *rowName[ROWS_SHOWN], *rowWhat[ROWS_SHOWN], *rowTime[ROWS_SHOWN], *noRows;

// Usage and the computer
static lv_obj_t *usePct[2], *useName[2], *useDetail[2], *useBar[2];
static lv_obj_t *monName[4], *monValue[4], *monBar[4], *noData;

// Garden and screensaver
static lv_obj_t *gardenImg, *saverImg, *saverTag, *saverTagLabel, *saverHint;
static lv_img_dsc_t gardenDsc, saverDsc;

// More
enum MoreRow { R_BACK, R_SAVER, R_BLUETOOTH, R_BRIGHT, R_TURN, MORE_ROWS };
static lv_obj_t *moreCard[MORE_ROWS], *moreValue[MORE_ROWS];
static int moreSel = 0, btSel = 0;

// Bluetooth
static lv_obj_t *btState, *btCount, *btCode, *btHelp, *btBtn[3], *btBtnLabel[3];

// Question and flash
static Ring askRing;
static lv_obj_t *ask, *askTool, *askBox, *askText, *denyBtn, *allowBtn, *allowFill, *allowTop, *allowLabel, *flashBox, *flashLabel;

static void buildHome(lv_obj_t *v) {
  ringInit(homeRing, v);
  lv_obj_t *c = lv_canvas_create(v);
  critter = c;
  lv_canvas_set_buffer(c, critterBuf, CR, CR, LV_IMG_CF_TRUE_COLOR);
  lv_obj_set_pos(c, (W - CR) / 2, 8);
  lv_canvas_fill_bg(c, C_BG, LV_OPA_COVER);
  homeTitle = text(v, 10, 80, &lv_font_montserrat_14, C_BLUE, "", 108);
  homeSub = text(v, 10, 97, &lv_font_montserrat_10, C_MUTED, "", 108);
  for (int i = 0; i < 8; i++) {
    homeDot[i] = box(v, 0, 111, 6, 6, C_BLUE, LV_RADIUS_CIRCLE);
    show(homeDot[i], false);
  }
}

static void buildList(lv_obj_t *v) {
  for (int i = 0; i < ROWS_SHOWN; i++) {
    rowBox[i] = box(v, 4, 4 + 30 * i, 120, 28, C_CARD, 6);
    rowDot[i] = box(rowBox[i], 6, 9, 9, 9, C_BLUE, LV_RADIUS_CIRCLE);
    rowName[i] = text(rowBox[i], 20, 2, &lv_font_montserrat_12, C_TEXT, "", 68, LV_TEXT_ALIGN_LEFT);
    rowTime[i] = text(rowBox[i], 88, 4, &lv_font_montserrat_10, C_MUTED, "", 28, LV_TEXT_ALIGN_RIGHT);
    rowWhat[i] = text(rowBox[i], 20, 16, &lv_font_montserrat_10, C_MUTED, "", 96, LV_TEXT_ALIGN_LEFT);
    show(rowBox[i], false);
  }
  noRows = text(v, 8, 52, &lv_font_montserrat_14, C_MUTED, "No sessions", 112);
}

static void buildStats(lv_obj_t *v) {
  const char *names[2] = {"Session", "Week"};
  for (int i = 0; i < 2; i++) {
    int y = 8 + i * 58;
    useName[i] = text(v, 8, y + 4, &lv_font_montserrat_12, C_MUTED, names[i]);
    usePct[i] = text(v, 60, y, &lv_font_montserrat_20, C_TEXT, "--", 60, LV_TEXT_ALIGN_RIGHT);
    useBar[i] = bar(v, 8, y + 26, 112, 8, C_BLUE);
    useDetail[i] = text(v, 8, y + 38, &lv_font_montserrat_10, C_MUTED, "", 112, LV_TEXT_ALIGN_LEFT);
  }
}

static void buildMonitor(lv_obj_t *v) {
  const char *names[4] = {"RAM free", "Disk free", "CPU", "GPU"};
  for (int i = 0; i < 4; i++) {
    int y = 6 + i * 30;
    monName[i] = text(v, 8, y + 2, &lv_font_montserrat_12, C_MUTED, names[i]);
    monValue[i] = text(v, 56, y, &lv_font_montserrat_14, C_TEXT, "", 64, LV_TEXT_ALIGN_RIGHT);
    monBar[i] = bar(v, 8, y + 19, 112, 6, C_BLUE);
  }
  noData = text(v, 8, 50, &lv_font_montserrat_14, C_MUTED, "No data from\nthe computer", 112);
}

static void buildBluetooth(lv_obj_t *v) {
  btState = text(v, 8, 8, &lv_font_montserrat_14, C_TEXT, "", 112);
  btCount = text(v, 8, 28, &lv_font_montserrat_10, C_MUTED, "", 112);
  btCode = text(v, 8, 20, &lv_font_montserrat_28, C_YELLOW, "", 112);
  btHelp = text(v, 8, 40, &lv_font_montserrat_10, C_MUTED, "", 112);
  lv_label_set_long_mode(btHelp, LV_LABEL_LONG_WRAP);
  lv_obj_set_height(btHelp, 33);
  const char *names[3] = {"Pair", "Forget", "Back"};
  for (int i = 0; i < 3; i++) {
    btBtn[i] = box(v, 8, 74 + i * 17, 112, 15, C_TRACK, 7);
    btBtnLabel[i] = text(btBtn[i], 0, 0, &lv_font_montserrat_10, C_TEXT, names[i], 112);
    lv_obj_set_y(btBtnLabel[i], 1);
  }
}

static void buildMore(lv_obj_t *v) {
  const char *names[MORE_ROWS] = {"Back", "Screensaver", "Bluetooth", "Brightness", "Turn screen"};
  for (int i = 0; i < MORE_ROWS; i++) {
    moreCard[i] = box(v, 4, 4 + 24 * i, 120, 22, C_CARD, 6);
    lv_obj_set_style_border_width(moreCard[i], 1, 0);
    lv_obj_set_style_border_color(moreCard[i], C_CLAY, 0);
    lv_obj_set_style_border_opa(moreCard[i], LV_OPA_TRANSP, 0);
    text(moreCard[i], 8, 4, &lv_font_montserrat_12, C_TEXT, names[i]);
    moreValue[i] = text(moreCard[i], 70, 6, &lv_font_montserrat_10, C_MUTED, "", 46, LV_TEXT_ALIGN_RIGHT);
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

  saverDsc = gardenDsc;
  saverImg = lv_img_create(top);
  lv_img_set_src(saverImg, &saverDsc);
  lv_obj_set_pos(saverImg, 0, 0);
  show(saverImg, false);
  saverTag = box(top, 8, H - 40, W - 16, 34, lv_color_hex(0x000000), 12, 200);
  saverTagLabel = text(saverTag, 0, 3, &lv_font_montserrat_14, C_TEXT, "", W - 16);
  saverHint = text(saverTag, 0, 20, &lv_font_montserrat_10, C_MUTED, "click: next  hold: keep", W - 16);
  show(saverTag, false);
}

static void buildOverlays(lv_obj_t *top) {
  ask = box(top, 0, 0, W, H, C_BG, 0);
  ringInit(askRing, ask);
  askTool = text(ask, 10, 9, &lv_font_montserrat_14, C_YELLOW, "", 108);
  askBox = box(ask, 10, 28, 108, 60, C_CARD, 6);
  lv_obj_t *clip = askBox;
  askText = lv_label_create(clip);
  lv_obj_set_pos(askText, 4, 2);
  lv_obj_set_width(askText, 100);
  lv_label_set_long_mode(askText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(askText, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_color(askText, C_TEXT, 0);
  denyBtn = box(ask, 10, 92, 50, 27, lv_color_hex(0x3A1F25), 13);
  text(denyBtn, 0, 1, &lv_font_montserrat_10, C_MUTED, "click", 50);
  text(denyBtn, 0, 11, &lv_font_montserrat_12, C_RED, "Deny", 50);
  allowBtn = box(ask, 66, 92, 52, 27, lv_color_hex(0x163524), 13);
  lv_obj_set_style_clip_corner(allowBtn, true, 0);
  allowFill = box(allowBtn, 0, 0, 0, 27, lv_color_hex(0x24663E), 0);
  allowTop = text(allowBtn, 0, 1, &lv_font_montserrat_10, C_MUTED, "hold", 52);
  allowLabel = text(allowBtn, 0, 11, &lv_font_montserrat_12, C_GREEN, "Allow", 52);
  show(ask, false);

  flashBox = box(top, 0, 0, W, H, C_GREEN, 0);
  flashLabel = text(flashBox, 0, 52, &lv_font_montserrat_20, C_BG, "", W);
  show(flashBox, false);
  blank = box(top, 0, 0, W, H, lv_color_hex(0x000000), 0);
  show(blank, false);
}

static void buildUi() {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C_BG, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < PAGE_COUNT; i++) {
    views[i] = box(scr, 0, 0, W, H, C_BG, 0);
    show(views[i], i == page);
  }
  buildHome(views[PG_HOME]);
  buildList(views[PG_LIST]);
  buildStats(views[PG_STATS]);
  buildMonitor(views[PG_MONITOR]);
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

static void closeSaver() { saverScene = saverFrame = -1; }
static void paintGardenNow() { paintGarden(garden, today, hourNow, gardenHold); }

static const char *pageWhy = "start";  // what last moved the page, for WHY?
static uint32_t pageAt = 0, presses = 0, wokeAt = 0;
static void setPage(int next) {
  next = constrain(next, 0, PAGE_COUNT - 1);
  if (next == page) return;
  page = next;
  pageAt = millis();
  for (int i = 0; i < PAGE_COUNT; i++) show(views[i], i == page);
  show(blank, true);
  blankUntil = millis() + 50;
  if (page == PG_GARDEN) paintGardenNow();
  if (page != PG_BLUETOOTH) pairingUntil = 0;
  else btSel = 0;
  if (page == PG_MORE) moreSel = 0;
  bleChanged = true;
  tell(String("V\t") + PAGE_NAME[page]);
}

static void stepPage(int by) {
  pageWhy = by > 0 ? "click" : "double";
  int at = 0;
  for (int i = 0; i < CYCLE_LEN; i++)
    if (CYCLE[i] == page) at = i;
  setPage(CYCLE[(at + by + CYCLE_LEN) % CYCLE_LEN]);
}

static void flashText(const char *s, lv_color_t colour) {
  lv_obj_set_style_bg_color(flashBox, colour, 0);
  lv_label_set_text(flashLabel, s);
  show(flashBox, true);
  flashUntil = millis() + 900;
}

static void answer(const char *what) {
  Serial.printf("D\t%s\t%s\n", q.id.c_str(), what);
  if (bleSecure && bleHasKey) bleSend("D\t" + q.id + "\t" + what + "\t" + sign("D|" + q.id + "|" + what));
  q.active = false;
  show(ask, false);
  bool allow = !strcmp(what, "allow"), deny = !strcmp(what, "deny");
  flashText(allow ? "ALLOWED" : deny ? "DENIED" : "ON THE PC", allow ? C_GREEN : deny ? C_RED : C_BLUE);
}

static void hideQuestion() {
  q.active = false;
  show(ask, false);
}

static void askQuestion(const String &id, const String &tool, const String &body, bool allowable, int seconds) {
  q.active = true;
  q.id = id;
  q.start = millis();
  q.timeout = max(seconds, 5) * 1000UL;
  show(flashBox, false);
  flashUntil = 0;
  int cut = tool.lastIndexOf("__");  // mcp__server__tool: the tool is what matters
  put(askTool, ascii(cut >= 0 ? tool.substring(cut + 2) : tool));
  lv_label_set_text(askText, ascii(body).c_str());
  lv_obj_update_layout(ask);
  // Never offer to approve something that is not entirely on screen.
  q.allowable = allowable && lv_obj_get_height(askText) <= lv_obj_get_height(askBox) - 4;
  lv_label_set_text(allowLabel, q.allowable ? "Allow" : "On the PC");
  lv_obj_set_style_text_color(allowLabel, q.allowable ? C_GREEN : C_MUTED, 0);
  lv_obj_set_width(allowFill, 0);
  askRing.shown = -1;
  show(ask, true);
  quietSince = millis();
  saverShowing = false;
}

// ---------------------------------------------------------------- the mascot

static void drawCritter() {
  int idx = 1;
  for (int i = 0; i < 12; i++)
    if (state == NAMES[i]) idx = i;
  int key = idx * 8 + millis() / (MASCOT_MS[idx] * 10) % 8;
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
    for (int n = mascotData[r]; n && at < CR * CR; n--) critterBuf[at++] = colour;
  }
  lv_obj_invalidate(critter);
}

// ---------------------------------------------------------------- updates

static lv_color_t levelColour(int pct) { return pct >= 85 ? C_RED : pct >= 60 ? C_YELLOW : C_GREEN; }

static void updateHome() {
  lv_color_t accent = stateColour(state);
  setColourIf(homeTitle, LV_STYLE_TEXT_COLOR, accent);
  put(homeTitle, ascii(title));
  put(homeSub, ascii(detail));
  drawCritter();
  if (btnHeld && page == PG_HOME && busy()) ringSet(homeRing, btnHeld * 100 / 800, C_RED);  // the brake
  else ringSet(homeRing, usage.sPct, levelColour(usage.sPct));
  int n = 0;
  lv_color_t colours[8];
  for (int i = 0; i < rowCount && n < 8; i++)
    if (!rows[i].depth) colours[n++] = stateColour(rows[i].state);
  if (!n)
    for (; n < min(sessions, 8); n++) colours[n] = accent;
  for (int i = 0; i < 8; i++) {
    show(homeDot[i], i < n);
    if (i < n) {
      lv_obj_set_x(homeDot[i], W / 2 - n * 5 + i * 10 + 2);
      setColourIf(homeDot[i], LV_STYLE_BG_COLOR, colours[i]);
    }
  }
}

static void updateList() {
  show(noRows, rowCount == 0);
  for (int i = 0; i < ROWS_SHOWN; i++) {
    show(rowBox[i], i < rowCount);
    if (i >= rowCount) continue;
    int indent = rows[i].depth ? 10 : 0;
    lv_obj_set_x(rowBox[i], 4 + indent);
    lv_obj_set_width(rowBox[i], 120 - indent);
    lv_obj_set_x(rowTime[i], 88 - indent);
    lv_obj_set_width(rowWhat[i], 96 - indent);
    setColourIf(rowDot[i], LV_STYLE_BG_COLOR, stateColour(rows[i].state));
    put(rowName[i], ascii(rows[i].name));
    put(rowWhat[i], ascii(rows[i].what));
    put(rowTime[i], clockText(i));
  }
}

static void updateStats() {
  int pct[2] = {usage.sPct, usage.wPct};
  for (int i = 0; i < 2; i++) {
    lv_color_t c = pct[i] >= 90 ? C_RED : pct[i] >= 75 ? C_YELLOW : C_BLUE;
    setColourIf(useBar[i], LV_STYLE_BG_COLOR, c, LV_PART_INDICATOR);
    lv_bar_set_value(useBar[i], max(pct[i], 0), LV_ANIM_ON);
    put(usePct[i], pct[i] < 0 ? String("--") : String(pct[i]) + "%");
    setColourIf(usePct[i], LV_STYLE_TEXT_COLOR, pct[i] >= 90 ? C_RED : pct[i] >= 75 ? C_YELLOW : C_TEXT);
    String d;
    if (pct[i] < 0) d = "no data yet";
    else if (i == 0) d = usage.sSecs > 0 ? "resets in " + shortSpan(usage.sSecs) : "";
    else d = fullIn >= 0 && fullIn < 7L * 86400 ? "full in " + shortSpan(fullIn) : usage.wWhen.length() ? usage.wWhen : "";
    put(useDetail[i], d);
  }
}

static void updateMonitor() {
  bool fresh = pc.at && millis() - pc.at < 5000;
  for (int i = 0; i < 4; i++) {
    show(monName[i], fresh);
    show(monValue[i], fresh);
    show(monBar[i], fresh);
  }
  show(noData, !fresh);
  if (!fresh) return;
  long freeMB[2] = {pc.ramFree, pc.diskFree}, totalMB[2] = {pc.ramTotal, pc.diskTotal};
  for (int i = 0; i < 4; i++) {
    int used;  // how full: the bar fills as things get worse
    String value;
    lv_color_t c;
    if (i < 2) {
      int freePct = totalMB[i] ? (int)(100LL * freeMB[i] / totalMB[i]) : 0;
      used = 100 - freePct;
      c = freePct < 10 ? C_RED : freePct < 25 ? C_YELLOW : C_GREEN;
      float gb = freeMB[i] / 1024.0f;
      value = gb >= 1000 ? String(gb / 1024.0f, 1) + " TB" : String(gb, gb < 10 ? 1 : 0) + " GB";
    } else {
      int load = i == 2 ? pc.cpu : pc.gpu;
      used = max(load, 0);
      c = load >= 90 ? C_RED : load >= 70 ? C_YELLOW : C_BLUE;
      value = load >= 0 ? String(load) + "%" : String("--");
    }
    put(monValue[i], value);
    setColourIf(monValue[i], LV_STYLE_TEXT_COLOR, c);
    setColourIf(monBar[i], LV_STYLE_BG_COLOR, c, LV_PART_INDICATOR);
    lv_bar_set_value(monBar[i], used, LV_ANIM_ON);
  }
}

static void updateBluetooth() {
  if (!bleChanged && !pairingUntil && page == PG_BLUETOOTH) {
  } else {
    bleChanged = false;
    bool pairing = pairingOpen();
    put(btState, bleSecure ? "Connected" : passkey ? "Pairing code" : pairing ? "Pairing..." : "Not connected");
    setColourIf(btState, LV_STYLE_TEXT_COLOR, bleSecure ? C_GREEN : passkey ? C_YELLOW : C_TEXT);
    put(btCount, "Paired computers: " + String(NimBLEDevice::getNumBonds()));
    char code[8] = "";
    if (passkey) snprintf(code, sizeof(code), "%06lu", (unsigned long)passkey);
    put(btCode, code);
    show(btCode, passkey != 0);
    show(btState, !passkey);
    show(btCount, !passkey);
    put(btHelp, passkey ? String("") : pairing ? "PC: Bluetooth > Add device > " + String(bleName) : String("Hold Pair, then add it\nin the PC's Bluetooth."));
  }
  for (int i = 0; i < 3; i++) {
    setColourIf(btBtn[i], LV_STYLE_BG_COLOR, i == btSel ? C_CLAY : C_TRACK);
    setColourIf(btBtnLabel[i], LV_STYLE_TEXT_COLOR, i == btSel ? lv_color_black() : C_TEXT);
  }
}

static String choiceName(int c) {
  return c == ZEN_ID ? String("Zen garden") : c >= 0 ? "Scene " + String(c + 1) + " of " + String(saverCount) : String("All scenes");
}

static void updateMore() {
  for (int i = 0; i < MORE_ROWS; i++) {
    setNumIf(moreCard[i], LV_STYLE_BORDER_OPA, i == moreSel ? LV_OPA_COVER : LV_OPA_TRANSP);
    setColourIf(moreCard[i], LV_STYLE_BG_COLOR, i == moreSel ? C_TRACK : C_CARD);
  }
  put(moreValue[R_SAVER], saverChoice == ZEN_ID ? String("Zen") : saverChoice < 0 ? String("All") : "Scene " + String(saverChoice + 1));
  put(moreValue[R_BLUETOOTH], bleSecure ? String("On") : pairingOpen() ? String("Pairing") : "Paired " + String(NimBLEDevice::getNumBonds()));
  put(moreValue[R_BRIGHT], brightness == 0 ? "Low" : brightness == 1 ? "Med" : "High");
  put(moreValue[R_TURN], String(rotation * 90) + " deg");
}

static void applyBrightness() { ledcWrite(0, faceDown ? 0 : LEVELS[brightness % 3]); }  // PWM channel 0

// ---------------------------------------------------------------- screensaver (live scenes)

static void showTag(const String &s, bool hint) {
  put(saverTagLabel, s);
  show(saverHint, hint);
  show(saverTag, true);
  tagUntil = millis() + (hint ? 3600000UL : 1800UL);
}

static void showCanvas() {
  lv_img_cache_invalidate_src(&saverDsc);
  lv_img_cache_invalidate_src(&gardenDsc);
  lv_obj_invalidate(saverImg);
}

static bool paintZen() {
  if (!zenReady()) return false;
  zenTick();
  drawZen(canvas);
  closeSaver();
  showCanvas();
  return true;
}

static bool paintSaver() {
  static uint32_t lastDrawn = 0;
  if (!canvas.getBuffer()) return false;
  if (saverChoice == ZEN_ID && paintZen()) return true;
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
  drawScene(canvas, saverScene, millis() - sceneStart);
  showCanvas();
  return true;
}

static void updateSaver() {
  bool wanted = (page == PG_SAVER || saverShowing) && !q.active;
  bool ok = wanted && paintSaver();
  show(saverImg, ok);
  if (!wanted) {
    closeSaver();
    if (zen.sand) zenFree();  // the sand is only kept while the zen garden is on show
  }
  if (tagUntil && (millis() > tagUntil || (page != PG_SAVER && !saverShowing))) {
    tagUntil = 0;
    show(saverTag, false);
  }
}

// Screensaver choice: all scenes, each scene, then the zen garden.
static int nextChoice(int c, int by) {
  int n = saverCount + 2, at = c < 0 ? 0 : c == ZEN_ID ? n - 1 : c + 1;  // 0 all, 1.. scenes, last zen
  at = (at + by + n) % n;
  return at == 0 ? -1 : at == n - 1 ? ZEN_ID : at - 1;
}

static void showChoice() {
  closeSaver();
  showTag(choiceName(saverChoice), true);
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
  tagUntil = millis();
  closeSaver();
  setPage(PG_MORE);
}

// ---------------------------------------------------------------- button

// The screen is the button. A click moves on, a double click goes back, a hold acts. A question: click Deny, hold Allow.
enum { EV_NONE, EV_CLICK, EV_DOUBLE, EV_HOLD };
static const uint32_t DOUBLE_GAP = 320;

static uint32_t holdFor() {  // how long a hold has to last here
  if (q.active) return q.allowable ? 1000 : 700;
  if (page == PG_GARDEN && !garden.planted && today) return 1500;
  if (page == PG_HOME && busy()) return 800;
  return 600;
}
static bool fastClick() { return q.active || saverShowing || !lv_obj_has_flag(flashBox, LV_OBJ_FLAG_HIDDEN); }  // no waiting for a second click

static int pollButton() {
  static bool raw = false, stable = false, longDone = false, pending = false;
  static uint32_t changed = 0, pressedAt = 0, clickAt = 0;
  bool now_ = digitalRead(BUTTON) == LOW;
  uint32_t now = millis();
  if (now_ != raw) {
    raw = now_;
    changed = now;
  }
  int ev = EV_NONE;
  if (now - changed > 25 && raw != stable) {
    stable = raw;
    if (stable) {
      pressedAt = now;
      longDone = false;
    } else if (!longDone) {  // let go: a click
      if (fastClick()) ev = EV_CLICK;
      else if (pending && now - clickAt < DOUBLE_GAP) {
        pending = false;
        ev = EV_DOUBLE;
      } else {
        pending = true;
        clickAt = now;
      }
    }
  }
  btnHeld = stable && !longDone ? now - pressedAt : 0;
  if (btnHeld && btnHeld >= holdFor()) {
    longDone = true;
    pending = false;
    btnHeld = 0;
    ev = EV_HOLD;
  }
  if (!ev && pending && now - clickAt >= DOUBLE_GAP) {
    pending = false;
    ev = EV_CLICK;
  }
  return ev;
}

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
    case R_TURN:  // the next of the four ways up (the layouts are square: no restart)
      rotation = (rotation + 1) & 3;
      prefs.putUChar("rot", rotation);
      lcd.setRotation(rotation);
      lv_obj_invalidate(lv_scr_act());
      break;
    default:
      setPage(PG_HOME);
      return;
  }
  updateMore();
}

static void btActivate() {
  if (btSel == 0) {
    pairingUntil = millis() + PAIRING_TIME;
  } else if (btSel == 1) {
    bleForget();
  } else {
    setPage(PG_MORE);
    return;
  }
  bleChanged = true;
}

static void handleEvent(int e) {
  quietSince = millis();
  presses++;
  if (q.active) {
    if (e == EV_CLICK) answer("deny");
    else if (e == EV_HOLD) answer(q.allowable ? "allow" : "pc");
    return;
  }
  if (saverShowing) {  // the first press only wakes
    saverShowing = false;
    wokeAt = millis();
    return;
  }
  if (millis() - wokeAt < 500) return;  // a click right after waking (shake, screensaver) is not meant for the pages
  if (!lv_obj_has_flag(flashBox, LV_OBJ_FLAG_HIDDEN)) return;
  int by = e == EV_DOUBLE ? -1 : 1;
  if (page == PG_SAVER && saverChoosing) {
    if (e == EV_HOLD) {
      closeChoice(true);
    } else {
      saverChoice = nextChoice(saverChoice, by);
      showChoice();
    }
  } else if (page == PG_BLUETOOTH) {
    if (e == EV_HOLD) btActivate();
    else btSel = (btSel + by + 3) % 3;
  } else if (page == PG_MORE) {
    pageWhy = "more";
    if (e == EV_HOLD) moreActivate();
    else moreSel = (moreSel + by + MORE_ROWS) % MORE_ROWS;
    if (page == PG_MORE) updateMore();
  } else if (e == EV_HOLD) {
    if (page == PG_GARDEN && !garden.planted && today) plantSeed();
    else if (page == PG_HOME && busy()) {
      tell("B");
      flashText("STOPPING", C_RED);
    }
  } else {
    stepPage(by);
  }
}

// ---------------------------------------------------------------- motion (MPU6886): shake wakes, face down sleeps

static bool imuRead(uint8_t reg, uint8_t *to, int length) {
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) || (int)Wire.requestFrom(IMU_ADDR, length) != length) return false;
  for (int i = 0; i < length; i++) to[i] = Wire.read();
  return true;
}
static void imuWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

static void imuBegin() {
  Wire.begin(IMU_SDA, IMU_SCL, 400000);
  uint8_t id = 0;
  if (!imuRead(0x75, &id, 1) || id != 0x19) return;  // WHO_AM_I of the MPU6886
  imuWrite(0x6B, 0x80);                               // reset
  delay(30);
  imuWrite(0x6B, 0x01);  // awake, clock from the gyro
  delay(10);
  imuWrite(0x1C, 0x00);  // accelerometer +-2 g
  imuOk = true;
}

// Gravity along the sensor's three axes, in thousandths of g.
static bool imuTilt(int &x, int &y, int &z) {
  uint8_t d[6];
  if (!imuOk || !imuRead(0x3B, d, 6)) return false;
  x = (int16_t)(d[0] << 8 | d[1]) * 1000 / 16384;
  y = (int16_t)(d[2] << 8 | d[3]) * 1000 / 16384;
  z = (int16_t)(d[4] << 8 | d[5]) * 1000 / 16384;
  return true;
}

static const int FACE_UP_SIGN = 1;  // the sign of Z when the screen looks up
static void handleMotion() {
  static uint32_t last = 0, downSince = 0;
  static int px = 0, py = 0, pz = 0;
  uint32_t now = millis();
  if (now - last < 150) return;
  last = now;
  int x, y, z;
  if (!imuTilt(x, y, z)) return;
  if (abs(x - px) + abs(y - py) + abs(z - pz) > 250) {  // moved: picked up or shaken, so wake
    quietSince = now;
    if (saverShowing) wokeAt = now;
    saverShowing = false;
  }
  px = x, py = y, pz = z;
  bool down = faceSleep && z * FACE_UP_SIGN < -750;
  if (!down) downSince = 0;
  else if (!downSince) downSince = now | 1;
  bool now_down = downSince && now - downSince > 1200;
  if (now_down != faceDown) {
    faceDown = now_down;
    applyBrightness();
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

static void dumpCanvas() {
  Serial.printf("SHOT %d %d\n", W, H);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) Serial.printf("%04x", (unsigned)canvas.readPixel(x, y));
    Serial.println();
  }
}

static void onMonitor(const String &line) {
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
}

// sessions and subagents: depth, state, name, activity, seconds (split by 0x1F)
static void onRows(const String *p, int n) {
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

static void onHello(bool wireless) {
  lv_mem_monitor_t pool;
  lv_mem_monitor(&pool);
  char hello[160];
  snprintf(hello, sizeof(hello), "HELLO companion 1 %d %d up=%lus reset=%d board=%s ui=lvgl imu=%d heap=%u pool=%u", sdOk, 0,
           (unsigned long)(millis() / 1000), (int)esp_reset_reason(), BOARD, imuOk, (unsigned)ESP.getFreeHeap(), (unsigned)pool.free_size);
  if (wireless) bleSend(hello);
  else Serial.println(hello);
}

static void handleLine(const String &line, bool wireless) {
  String p[12];
  int n = split(line, p, 12);
  // Files, screenshots, tests and the key are for the cable only.
  if (wireless && (p[0] == "KEY" || p[0] == "SHOT" || p[0] == "PEEK" || p[0] == "SCENE" || p[0] == "LETTER" || p[0] == "SAVER" || p[0] == "ZEN" ||
                   p[0] == "PAIR" || p[0] == "FORGET" || p[0] == "ROT" || p[0] == "BTN" || p[0] == "TILT?"))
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
    if (p[1] != state || p[2] != title || p[3] != detail) stateSince = millis();
    if (p[1] != state && p[1] == "ask" && page != PG_HOME) {
      pageWhy = "ask";
      setPage(PG_HOME);
    }  // whatever you look at stays, unless Claude needs you
    if (!quiet(state) && quiet(p[1])) quietSince = millis();
    if (!quiet(p[1])) saverShowing = false;
    state = p[1];
    title = p[2];
    detail = p[3];
    sessions = p[4].toInt();
    if (!sessions) rowCount = 0;
  } else if (p[0] == "M") {
    onMonitor(line);
  } else if (p[0] == "U" && n >= 12) {
    usage.sPct = p[1].toInt();
    usage.sSecs = p[2].toInt();
    usage.wPct = p[3].toInt();
    usage.wWhen = p[4];
  } else if (p[0] == "A") {
    onRows(p, n);
  } else if (p[0] == "F" && n >= 3) {
    fullIn = p[2].toInt();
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
  } else if (p[0] == "SCENE" && n >= 3) {  // a scene at a given tenth of a second
    drawScene(canvas, constrain(p[1].toInt(), 0, SCENE_COUNT - 1), p[2].toInt() * 100UL);
    dumpCanvas();
  } else if (p[0] == "LETTER") {
    Serial.print(LETTER);
  } else if (p[0] == "PAGE?") {
    tell(String("V\t") + PAGE_NAME[page]);
  } else if (p[0] == "WHY?") {
    Serial.printf("WHY page=%s why=%s ago=%lums presses=%lu\n", PAGE_NAME[page], pageWhy, (unsigned long)(millis() - pageAt), (unsigned long)presses);
  } else if (p[0] == "PAGE" && n >= 2) {
    pageWhy = "serial";
    setPage(p[1].toInt());
    if (page == PG_MORE && n >= 3) {  // PAGE 5 row: move the highlight, for pictures
      moreSel = constrain((int)p[2].toInt(), 0, MORE_ROWS - 1);
      updateMore();
    }
  } else if (p[0] == "P" && n >= 6) {
    askQuestion(p[1], p[2], p[3], p[4] == "1", p[5].toInt());
  } else if (p[0] == "X" && n >= 2) {
    if (q.active && q.id == p[1]) hideQuestion();
  } else if (p[0] == "RELOAD") {
    Serial.printf("OK %d\n", SCENE_COUNT);
  } else if (p[0] == "SHOT") {
    Serial.setTxTimeoutMs(1000);
    Serial.printf("SHOT %d %d\n", W, H);
    shooting = true;
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
    shooting = false;
    Serial.setTxTimeoutMs(50);
  } else if (p[0] == "ROT" && n >= 2) {  // ROT 0..3: the way up
    rotation = p[1].toInt() & 3;
    prefs.putUChar("rot", rotation);
    lcd.setRotation(rotation);
    lv_obj_invalidate(lv_scr_act());
    Serial.printf("ROT %d\n", rotation);
  } else if (p[0] == "BTN" && n >= 2) {  // for tests: as if the button had been pressed
    handleEvent(p[1] == "double" ? EV_DOUBLE : p[1] == "hold" ? EV_HOLD : EV_CLICK);
  } else if (p[0] == "TILT?") {
    int x = 0, y = 0, z = 0;
    bool ok = imuTilt(x, y, z);
    Serial.printf("TILT %d %d %d ok=%d down=%d\n", x, y, z, ok, faceDown);
  } else if (p[0] == "PAIR") {  // opens pairing for two minutes and shows the code; ble-pair on the PC sends this
    pairingUntil = millis() + PAIRING_TIME;
    bleChanged = true;
    setPage(PG_BLUETOOTH);
    Serial.println("PAIR\tok");
  } else if (p[0] == "FORGET") {  // forgets every paired computer and the key
    bleForget();
    bleChanged = true;
    Serial.printf("FORGET\tok\t%s\n", NimBLEDevice::getAddress().toString().c_str());
  } else if (p[0] == "SAVER" && n >= 2) {  // SAVER choice (-1 all, 0.. a scene, 100 zen). Changes the saved choice.
    saverChoice = p[1].toInt();
    prefs.putChar("saver", saverChoice);
    closeSaver();
    setPage(PG_SAVER);
    showTag(choiceName(saverChoice), false);
  } else if (p[0] == "ZEN" && n >= 3) {  // for tests: ZEN seconds rocks. Replaces the saved zen garden.
    if (zenReady()) {
      zenPlan(p[2].toInt());
      for (long i = p[1].toInt() * 20L; i > 0; i--) zenStep(0.05f);
      zenSave();
      Serial.printf("ZEN phase=%d rocks=%d/%d stroke=%d/%d heap=%u\n", (int)zen.phase, zen.placed, zen.rockCount, zen.stroke, zen.strokeCount,
                    (unsigned)ESP.getFreeHeap());
    }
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
  if (shooting && w == W)  // a full redraw comes as full-width strips, top to bottom
    for (int j = 0; j < h; j++) {
      for (int i = 0; i < w; i++) Serial.printf("%04x", (unsigned)__builtin_bswap16(((uint16_t *)pixels)[j * w + i]));
      Serial.println();
    }
  lcd.pushImage(a->x1, a->y1, w, h, (const lgfx::swap565_t *)pixels);
  lv_disp_flush_ready(drv);
}

void setup() {
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);
  Serial.setTimeout(2000);
  Serial.setTxTimeoutMs(50);
  pinMode(BUTTON, INPUT_PULLUP);
  ledcSetup(0, 500, 8);  // the backlight is dimmed with PWM
  ledcAttachPin(PIN_BACKLIGHT, 0);
  ledcWrite(0, 0);

  prefs.begin("companion");
  brightness = prefs.getUChar("bri", 1) % 3;
  rotation = prefs.getUChar("rot", 0) & 3;
  ZZ = 1;
  ZEN_W = W;
  ZEN_H = H;
  lcd.init();
  lcd.setRotation(rotation);
  lcd.fillScreen(TFT_BLACK);
  canvas.setColorDepth(16);
  canvas.createSprite(W, H);  // 32 KB, taken first while the memory is in one piece

  lv_init();
  static lv_color_t draw[W * STRIP];  // the screen is drawn in strips
  static lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer, draw, NULL, W * STRIP);
  static lv_disp_drv_t display;
  lv_disp_drv_init(&display);
  display.hor_res = W;
  display.ver_res = H;
  display.flush_cb = flush;
  display.draw_buf = &buffer;
  lv_disp_t *disp = lv_disp_drv_register(&display);
  lv_theme_default_init(disp, C_CLAY, C_BLUE, true, &lv_font_montserrat_12);

  imuBegin();
  bleNameSet();
  buildUi();
  applyBrightness();
  sdOk = LittleFS.begin(true);  // formats the flash store the first time only
  saverCount = SCENE_COUNT;
  loadGarden();
  saverChoice = prefs.getChar("saver", -1);
  bleBegin();
  stateSince = quietSince = millis();
}

void loop() {
  handleSerial();
  handleBle();
  handleMotion();
  int e = pollButton();
  gardenHold = page == PG_GARDEN && !garden.planted ? btnHeld : 0;
  if (e) handleEvent(e);
  uint32_t now = millis();
  if (q.active && now - q.start >= q.timeout + 3000) hideQuestion();
  if (blankUntil && now > blankUntil) {
    blankUntil = 0;
    show(blank, false);
  }
  if (flashUntil && now > flashUntil) {
    flashUntil = 0;
    show(flashBox, false);
  }

  static uint32_t lastUi = 0;
  if (now - lastUi >= 50) {
    lastUi = now;
    if (q.active) {
      uint32_t elapsed = now - q.start;
      ringSet(askRing, 100 - min<uint32_t>(100, elapsed * 100 / q.timeout), now / 300 % 2 ? C_YELLOW : lv_color_hex(0xE0B020));
      if (btnHeld && q.allowable) lv_obj_set_width(allowFill, min<uint32_t>(52, btnHeld * 52 / 1000));
      else lv_obj_set_width(allowFill, 0);
    }
    if (!q.active && quiet(state) && now - quietSince > SAVER_AFTER && page != PG_SAVER && !faceDown) saverShowing = true;
    if (page == PG_HOME) updateHome();
    if (page == PG_LIST) updateList();
    if (page == PG_STATS) updateStats();
    if (page == PG_MONITOR) updateMonitor();
    if (page == PG_BLUETOOTH) updateBluetooth();
    if (page == PG_MORE) updateMore();
    if (page == PG_GARDEN && !saverShowing) {
      paintGardenNow();
      lv_obj_invalidate(gardenImg);
    }
    updateSaver();
  }
  lv_timer_handler();
  delay(4);
}
