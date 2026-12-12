// Claude Code companion for the ESP32-S3 0.96" dongle (160x80): LVGL interface, Bluetooth, garden.
//
// Same serial protocol as the CYD (firmware-cyd/src/main.cpp) and the first dongle firmware, so the computer side
// needs no change. Understood here:
//   ?   S state title detail sessions   T done tools allowed denied   P id tool text allowable seconds   X id
//   M ... (PC monitor)   U ... (usage)   F fullAt secs   R workMin waitMin strip slot   W number [...]   G date hour visited
//   PAGE n | PAGE? | SHOT | PEEK | LETTER | PUT name size | RELOAD | AUTH nonce | KEY hex
// The dongle answers a question with  D id allow|deny|pc [signature]  and reports the visible page with  V name.
#include <Arduino.h>
#include <Preferences.h>
#include <SD_MMC.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lvgl.h>

#include "../../firmware/src/letter.h"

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

static Panel lcd;
static LGFX_Sprite canvas(&lcd);  // the garden is drawn here (garden.h), then shown by LVGL
static Preferences prefs;
static const int BUTTON = 0;
static const int W = 160, H = 80;
static bool sdOk = false;
static uint8_t rotation = 3;

#include "../../firmware-cyd/src/ble.h"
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
enum Page { PG_STATUS, PG_MONITOR, PG_STATS, PG_SAVER, PG_GARDEN, PG_BLUETOOTH, PAGE_COUNT };
static const char *PAGE_NAME[] = {"status", "monitor", "stats", "saver", "garden", "bluetooth"};
static int page = PG_STATUS;

static struct {
  long ramFree = 0, ramTotal = 0, diskFree = 0, diskTotal = 0, down = 0, up = 0;
  int cpu = 0, gpu = -1, temp = -1;
  uint32_t at = 0;
} pc;
static struct {
  int sPct = -1, sSecs = -1, wPct = -1;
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

struct Question {
  bool active = false, allowable = false;
  String id, tool, text;
  uint32_t start = 0, timeout = 20000;
} q;
static uint32_t holdStart = 0, flashUntil = 0, gardenHold = 0;
static bool armed = false;
static uint32_t pressedAt = 0, tapAt = 0;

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
  sdOk = SD_MMC.begin("/sdcard", false, false);
  if (!sdOk) {
    SD_MMC.end();
    sdOk = SD_MMC.begin("/sdcard", true, false);
  }
  if (!sdOk) SD_MMC.end();
}

// ---------------------------------------------------------------- the screens

static lv_obj_t *views[PAGE_COUNT];
static lv_obj_t *topLayer;  // question, answer flash, recap, screensaver

// Status
static const int LINE = 11, DETAIL_H = 3 * LINE + 1, ASK_H = 3 * LINE + 1;  // clip boxes hold whole lines
static lv_obj_t *glow, *critter, *titleLabel, *detailBox, *detailLabel, *timeLabel, *dots[6], *activity;
static lv_color_t critterBuf[64 * 64];
static lv_img_dsc_t critterDsc;
static int critterShown = -1;

// Monitor
static lv_obj_t *monLabel[2], *monValue[2], *monBar[2], *cpuRing, *gpuRing, *cpuText, *gpuText, *netText, *netChart, *noData;
static lv_chart_series_t *netSeries;

// Stats
static lv_obj_t *levelLabel, *levelBar, *tile[3], *useBar[2], *useText[2], *ribbon, *workText;

// Garden / saver
static lv_obj_t *gardenImg, *saverImg, *saverNone, *saverTag, *saverTagLabel;
static lv_img_dsc_t gardenDsc, saverDsc;
static uint16_t *saverBuf = nullptr;

// Bluetooth
static lv_obj_t *btState, *btName, *btCount, *btHelp, *btCode, *btForget;

// Overlays
static lv_obj_t *ask, *askTool, *askText, *askHold, *askLeft, *askHint, *flashBox, *flashLabel, *recapBox;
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

static void buildStatus(lv_obj_t *v) {
  glow = box(v, 1, 8, 66, 66, C_CLAY, LV_RADIUS_CIRCLE, 40);
  critterDsc.header.cf = LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED;
  critterDsc.header.w = 64;
  critterDsc.header.h = 64;
  critterDsc.data_size = sizeof(critterBuf);
  critterDsc.data = (const uint8_t *)critterBuf;
  critter = lv_img_create(v);
  lv_img_set_src(critter, &critterDsc);
  lv_obj_set_pos(critter, 2, 9);
  titleLabel = text(v, 72, 3, &lv_font_montserrat_14, C_CLAY);
  lv_obj_set_width(titleLabel, 86);
  lv_label_set_long_mode(titleLabel, LV_LABEL_LONG_DOT);
  detailBox = box(v, 72, 22, 88, DETAIL_H, C_BG, 0, LV_OPA_TRANSP);
  detailLabel = text(detailBox, 0, 0, &lv_font_montserrat_10, C_TEXT);
  lv_obj_set_width(detailLabel, 86);
  lv_label_set_long_mode(detailLabel, LV_LABEL_LONG_WRAP);
  timeLabel = text(v, 72, 66, &lv_font_montserrat_10, C_MUTED);
  for (int i = 0; i < 6; i++) dots[i] = box(v, W - 7 - i * 8, 68, 6, 6, C_CLAY, LV_RADIUS_CIRCLE);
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

static void buildMonitor(lv_obj_t *v) {
  const char *names[] = {"RAM free", "SSD free"};
  for (int i = 0; i < 2; i++) {
    int y = 3 + i * 38;
    monLabel[i] = text(v, 4, y, &lv_font_montserrat_10, C_MUTED, names[i]);
    monValue[i] = text(v, 4, y + 10, &lv_font_montserrat_14, C_GREEN, "--");
    monBar[i] = bar(v, 4, y + 29, 82, 5, C_GREEN);
  }
  cpuRing = ring(v, 92, 2, 32, C_BLUE, &cpuText);
  gpuRing = ring(v, 126, 2, 32, C_BLUE, &gpuText);
  text(v, 98, 36, &lv_font_montserrat_10, C_MUTED, "CPU");
  text(v, 132, 36, &lv_font_montserrat_10, C_MUTED, "GPU");
  netChart = lv_chart_create(v);
  lv_obj_set_pos(netChart, 92, 50);
  lv_obj_set_size(netChart, 66, 16);
  lv_obj_set_style_bg_opa(netChart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(netChart, 0, 0);
  lv_obj_set_style_pad_all(netChart, 0, 0);
  lv_obj_set_style_size(netChart, 0, LV_PART_INDICATOR);
  lv_obj_set_style_line_width(netChart, 2, LV_PART_ITEMS);
  lv_chart_set_type(netChart, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(netChart, 33);
  lv_chart_set_div_line_count(netChart, 0, 0);
  lv_chart_set_range(netChart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
  netSeries = lv_chart_add_series(netChart, C_CLAY, LV_CHART_AXIS_PRIMARY_Y);
  lv_chart_set_all_value(netChart, netSeries, 0);
  netText = text(v, 92, 68, &lv_font_montserrat_10, C_MUTED, "");
  noData = text(v, 0, 34, &lv_font_montserrat_12, C_MUTED, "no data from the PC");
  lv_obj_set_width(noData, W);
  lv_obj_set_style_text_align(noData, LV_TEXT_ALIGN_CENTER, 0);
}

static void drawRibbon(lv_event_t *e) {
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target(e), &a);
  lv_draw_rect_dsc_t paint;
  lv_draw_rect_dsc_init(&paint);
  auto fill = [&](int from, int to, lv_color_t colour) {
    lv_area_t r = {(lv_coord_t)(a.x1 + from), a.y1, (lv_coord_t)(a.x1 + to - 1), a.y2};
    paint.bg_color = colour;
    lv_draw_rect(ctx, &paint, &r);
  };
  for (int i = 0, j; i < (int)dayStrip.length() && i < 144; i = j) {
    for (j = i + 1; j < (int)dayStrip.length() && j < 144 && dayStrip[j] == dayStrip[i]; j++) {}
    if (dayStrip[i] != '.') fill(i, j, dayStrip[i] == 'w' ? C_CLAY : C_YELLOW);
  }
  for (int hour = 6; hour < 24; hour += 6) fill(hour * 6, hour * 6 + 1, C_MUTED);
  if (daySlot >= 0) fill(daySlot, daySlot + 2, C_TEXT);
}

static void buildStats(lv_obj_t *v) {
  levelLabel = text(v, 5, 1, &lv_font_montserrat_14, C_CLAY, "Level 1");
  levelBar = bar(v, 72, 6, 84, 7, C_YELLOW);
  const char *caption[] = {"done", "tools", "yes/no"};
  for (int i = 0; i < 3; i++) {
    lv_obj_t *c = box(v, 4 + i * 52, 19, 49, 27, C_CARD, 6);
    tile[i] = text(c, 0, 2, &lv_font_montserrat_14, C_TEXT, "0");
    lv_obj_set_width(tile[i], 49);
    lv_obj_set_style_text_align(tile[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *cap = text(c, 0, 16, &lv_font_montserrat_10, C_MUTED, caption[i]);
    lv_obj_set_width(cap, 49);
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
  }
  const char *rows[] = {"5h", "7d"};
  for (int i = 0; i < 2; i++) {
    text(v, 4, 49 + i * 11, &lv_font_montserrat_10, C_MUTED, rows[i]);
    useBar[i] = bar(v, 20, 52 + i * 11, 60, 4, C_BLUE);
    useText[i] = text(v, 86, 49 + i * 11, &lv_font_montserrat_10, C_MUTED, "--");
  }
  ribbon = box(v, 8, 73, 144, 5, C_TRACK, 0);
  lv_obj_add_event_cb(ribbon, drawRibbon, LV_EVENT_DRAW_MAIN_END, NULL);
  workText = text(v, 4, 36, &lv_font_montserrat_10, C_MUTED, "");  // replaced by the day line below the tiles
  lv_obj_add_flag(workText, LV_OBJ_FLAG_HIDDEN);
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
  saverNone = text(top, 0, 34, &lv_font_montserrat_12, C_MUTED, "no scenes on the SD card");
  lv_obj_set_width(saverNone, W);
  lv_obj_set_style_text_align(saverNone, LV_TEXT_ALIGN_CENTER, 0);
  saverTag = box(top, 14, 62, 132, 15, lv_color_hex(0x000000), 7, 200);
  saverTagLabel = text(saverTag, 0, 1, &lv_font_montserrat_12, C_TEXT);
  lv_obj_set_width(saverTagLabel, 132);
  lv_obj_set_style_text_align(saverTagLabel, LV_TEXT_ALIGN_CENTER, 0);
  show(saverImg, false);
  show(saverNone, false);
  show(saverTag, false);
}

static void buildBluetooth(lv_obj_t *v) {
  btName = text(v, 6, 4, &lv_font_montserrat_12, C_CLAY, bleName);
  btState = text(v, 6, 20, &lv_font_montserrat_12, C_TEXT);
  btCount = text(v, 6, 34, &lv_font_montserrat_10, C_MUTED);
  btCode = text(v, 0, 22, &lv_font_montserrat_24 ? &lv_font_montserrat_24 : &lv_font_montserrat_20, C_YELLOW, "");
  lv_obj_set_width(btCode, W);
  lv_obj_set_style_text_align(btCode, LV_TEXT_ALIGN_CENTER, 0);
  btHelp = text(v, 6, 48, &lv_font_montserrat_10, C_MUTED);
  lv_obj_set_width(btHelp, 150);
  lv_label_set_long_mode(btHelp, LV_LABEL_LONG_WRAP);
  btForget = box(v, 0, H - 3, 0, 3, C_RED, 0);
}

static void buildOverlays(lv_obj_t *top) {
  ask = box(top, 0, 0, W, H, C_BG, 0);
  box(ask, 0, 0, W, 15, C_YELLOW, 0);
  askTool = text(ask, 4, 2, &lv_font_montserrat_12, lv_color_black());
  lv_obj_set_width(askTool, 150);
  lv_label_set_long_mode(askTool, LV_LABEL_LONG_DOT);
  lv_obj_t *clip = box(ask, 4, 18, 120, ASK_H, C_BG, 0, LV_OPA_TRANSP);
  askText = text(clip, 0, 0, &lv_font_montserrat_10, C_TEXT);
  lv_obj_set_width(askText, 120);
  lv_label_set_long_mode(askText, LV_LABEL_LONG_WRAP);
  askHold = lv_arc_create(ask);
  lv_obj_set_pos(askHold, 126, 18);
  lv_obj_set_size(askHold, 30, 30);
  lv_arc_set_rotation(askHold, 270);
  lv_arc_set_bg_angles(askHold, 0, 360);
  lv_arc_set_range(askHold, 0, 100);
  lv_obj_remove_style(askHold, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(askHold, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(askHold, 4, LV_PART_MAIN);
  lv_obj_set_style_arc_width(askHold, 4, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(askHold, C_TRACK, LV_PART_MAIN);
  lv_obj_set_style_arc_color(askHold, C_GREEN, LV_PART_INDICATOR);
  lv_obj_t *yes = text(askHold, 0, 0, &lv_font_montserrat_10, C_GREEN, "yes");
  lv_obj_center(yes);
  askHint = text(ask, 4, 62, &lv_font_montserrat_10, C_MUTED);
  askLeft = bar(ask, 0, H - 3, W, 3, C_YELLOW);
  lv_obj_set_style_radius(askLeft, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(askLeft, 0, LV_PART_INDICATOR);
  lv_obj_set_style_anim_time(askLeft, 0, 0);
  show(ask, false);

  flashBox = box(top, 0, 0, W, H, C_GREEN, 0);
  flashLabel = text(flashBox, 0, 28, &lv_font_montserrat_20, lv_color_black());
  lv_obj_set_width(flashLabel, W);
  lv_obj_set_style_text_align(flashLabel, LV_TEXT_ALIGN_CENTER, 0);
  show(flashBox, false);

  recapBox = box(top, 0, 0, W, H, C_BG, 0);
  recapTitle = text(recapBox, 0, 3, &lv_font_montserrat_14, C_CLAY, "While you were away");
  recapTasks = text(recapBox, 0, 24, &lv_font_montserrat_14, C_TEXT);
  recapWait = text(recapBox, 0, 44, &lv_font_montserrat_10, C_GREEN);
  recapLimit = text(recapBox, 0, 57, &lv_font_montserrat_10, C_TEXT);
  text(recapBox, 0, 69, &lv_font_montserrat_10, C_MUTED, "tap to close");
  for (lv_obj_t *l : {recapTitle, recapTasks, recapWait, recapLimit, lv_obj_get_child(recapBox, -1)}) {
    lv_obj_set_width(l, W);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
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
  bleChanged = true;
  tell(String("V\t") + PAGE_NAME[page]);
}

static void answer(const char *what) {
  Serial.printf("D\t%s\t%s\n", q.id.c_str(), what);
  if (bleSecure && bleHasKey) bleSend("D\t" + q.id + "\t" + what + "\t" + sign("D|" + q.id + "|" + what));
  q.active = false;
  holdStart = 0;
  show(ask, false);
  bool allow = !strcmp(what, "allow"), deny = !strcmp(what, "deny");
  lv_obj_set_style_bg_color(flashBox, allow ? C_GREEN : deny ? C_RED : C_BLUE, 0);
  lv_label_set_text(flashLabel, allow ? "ALLOWED" : deny ? "DENIED" : "ON PC");
  show(flashBox, true);
  lv_obj_set_style_bg_opa(flashBox, LV_OPA_COVER, 0);
  flashUntil = millis() + 900;
}

static void askQuestion(const String &id, const String &tool, const String &body, bool allowable, long seconds) {
  q.active = true;
  q.id = id;
  q.tool = tool;
  q.text = body;
  q.allowable = allowable;
  q.timeout = seconds * 1000UL;
  q.start = millis();
  armed = false;
  holdStart = tapAt = 0;
  lv_label_set_text(askTool, (String("? ") + ascii(tool)).c_str());
  lv_label_set_text(askText, ascii(body).c_str());
  lv_obj_scroll_to_y(lv_obj_get_parent(askText), 0, LV_ANIM_OFF);
  lv_label_set_text(askHint, allowable ? "hold:yes  2x:no  tap:PC" : "too long: tap to see on PC");
  lv_arc_set_value(askHold, 0);
  show(askHold, allowable);
  show(recapBox, false);
  show(ask, true);
  quietSince = millis();
  saverShowing = false;
}

static void openRecap() {
  recap.seen = recap.number;
  tell("W!");
  put(recapTasks, recap.tasks == 1 ? String("1 task finished") : recap.tasks ? String(recap.tasks) + " tasks finished" : String("No task finished"));
  put(recapWait, recap.waiting.length() ? "Needs you: " + ascii(recap.waiting) : String("Nothing is waiting for you"));
  lv_obj_set_style_text_color(recapWait, recap.waiting.length() ? C_YELLOW : C_GREEN, 0);
  String limit = recap.now >= 0 ? "Session limit " + String(recap.now) + "%" : String("");
  put(recapLimit, limit);
  put(recapTitle, "Away " + duration(recap.minutes * 60L));
  show(recapBox, true);
}

static bool recapDue() { return recap.number && recap.number != recap.seen && lv_obj_has_flag(recapBox, LV_OBJ_FLAG_HIDDEN); }

// ---------------------------------------------------------------- updating the screens

static void updateStatus() {
  lv_color_t accent = stateColour(state);
  lv_obj_set_style_bg_color(glow, accent, 0);
  lv_obj_set_style_text_color(titleLabel, accent, 0);
  lv_obj_set_style_bg_color(activity, accent, 0);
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
  if (lines > 3) {
    int step = (millis() - stateSince) / 1800 % (lines - 3 + 2);
    lv_obj_scroll_to_y(detailBox, min(lines - 3, step) * LINE, LV_ANIM_ON);
  } else {
    lv_obj_scroll_to_y(detailBox, 0, LV_ANIM_OFF);
  }

  int idx = 1;
  for (int i = 0; i < ANIM_COUNT; i++)
    if (state == NAMES[i]) idx = i;
  const Anim &a = anims[idx];
  int frame = a.data ? millis() / (a.dur * 10) % a.frames : (millis() / 100 % 30 ? 0 : 1);
  if (critterShown != idx * 64 + frame) {
    critterShown = idx * 64 + frame;
    lv_color_t key;
    key.full = LV_COLOR_CHROMA_KEY.full;
    for (auto &p : critterBuf) p = key;
    if (a.data) {
      const uint16_t *src = a.data + (size_t)a.w * a.h * frame;
      int scale = max(1, 64 / a.w), ox = (64 - a.w * scale) / 2, oy = (64 - a.h * scale) / 2;
      for (int j = 0; j < a.h * scale; j++)
        for (int i = 0; i < a.w * scale; i++) {
          uint16_t c = src[(j / scale) * a.w + i / scale];
          if (c) critterBuf[(oy + j) * 64 + ox + i].full = __builtin_bswap16(c);
        }
    } else {  // no card: a plain blinking face
      lv_color_t body = lv_color_hex(0xD97757);
      for (int j = 14; j < 46; j++)
        for (int i = 10; i < 54; i++) critterBuf[j * 64 + i] = body;
      for (int j = 22; j < (frame ? 25 : 32); j++)
        for (int i : {20, 21, 22, 23, 24, 40, 41, 42, 43, 44}) critterBuf[j * 64 + i] = lv_color_black();
    }
    lv_img_cache_invalidate_src(&critterDsc);
    lv_obj_invalidate(critter);
  }
}

static String rate(long bytes) { return bytes >= 1048576 ? String(bytes / 1048576.0f, 1) + "M" : String(bytes / 1024) + "K"; }

static void updateMonitor() {
  bool fresh = pc.at && millis() - pc.at < 5000;
  for (int i = 0; i < 2; i++) {
    show(monLabel[i], fresh);
    show(monValue[i], fresh);
    show(monBar[i], fresh);
  }
  for (lv_obj_t *o : {cpuRing, gpuRing, netChart, netText}) show(o, fresh);
  show(noData, !fresh);
  if (!fresh) return;
  long freeMB[2] = {pc.ramFree, pc.diskFree}, totalMB[2] = {pc.ramTotal, pc.diskTotal};
  for (int i = 0; i < 2; i++) {
    int freePct = totalMB[i] ? (int)(100LL * freeMB[i] / totalMB[i]) : 0;
    lv_color_t c = freePct < 10 ? C_RED : freePct < 25 ? C_YELLOW : C_GREEN;
    float gb = freeMB[i] / 1024.0f;
    put(monValue[i], String(gb, gb < 100 ? 1 : 0) + " GB");
    lv_obj_set_style_text_color(monValue[i], c, 0);
    lv_obj_set_style_bg_color(monBar[i], c, LV_PART_INDICATOR);
    lv_bar_set_value(monBar[i], 100 - freePct, LV_ANIM_ON);
  }
  auto hot = [](int pct) { return pct >= 90 ? C_RED : pct >= 70 ? C_YELLOW : C_BLUE; };
  setRing(cpuRing, pc.cpu, hot(pc.cpu));
  put(cpuText, String(pc.cpu));
  setRing(gpuRing, max(pc.gpu, 0), hot(pc.gpu));
  put(gpuText, pc.gpu >= 0 ? String(pc.gpu) : String("--"));
  put(netText, LV_SYMBOL_DOWNLOAD + rate(pc.down) + " " + LV_SYMBOL_UPLOAD + rate(pc.up));
}

static void pushNet() {  // one point per message from the PC
  static long peak = 1024;
  peak = max(peak * 98 / 100, pc.down);
  lv_chart_set_next_value(netChart, netSeries, (int)(100LL * pc.down / max(peak, 1024L)));
  lv_chart_refresh(netChart);
}

static void updateStats() {
  put(levelLabel, "Level " + String(1 + cDone / 10));
  lv_bar_set_value(levelBar, (cDone % 10) * 10, LV_ANIM_ON);
  put(tile[0], String(cDone));
  put(tile[1], String(cTools));
  put(tile[2], String(cAllow) + "/" + String(cDeny));
  int pct[2] = {usage.sPct, usage.wPct};
  for (int i = 0; i < 2; i++) {
    lv_color_t c = pct[i] >= 90 ? C_RED : pct[i] >= 75 ? C_YELLOW : C_BLUE;
    lv_obj_set_style_bg_color(useBar[i], c, LV_PART_INDICATOR);
    lv_bar_set_value(useBar[i], max(pct[i], 0), LV_ANIM_ON);
    String s = pct[i] < 0 ? String("--") : String(pct[i]) + "%";
    if (i == 0 && usage.sSecs > 0 && pct[0] >= 0) s += "  " + String(usage.sSecs / 3600) + "h" + String(usage.sSecs % 3600 / 60);
    if (i == 1 && fullIn >= 0) s += "  full " + String(fullIn / 3600) + "h" + String(fullIn % 3600 / 60);
    put(useText[i], s);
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
              : !bleHasKey ? String("USB: run setup.py ble-key")
                           : String("2 taps: pair  hold 4s: forget"));
}

// ---------------------------------------------------------------- screensaver (live scenes)

static void showTag(const String &s) {
  put(saverTagLabel, s);
  show(saverTag, true);
  tagUntil = millis() + 1800;
}

static String choiceName(int c) {
  return c == ZEN_ID ? String("Zen garden") : c >= 0 ? "Scene " + String(c + 1) + " of " + String(saverCount) : String("All scenes");
}

// Double tap on the screensaver page: all scenes, each one in turn, then the zen garden, then all again.
static void cycleSaverChoice() {
  int next = saverChoice < 0 ? (saverCount ? 0 : ZEN_ID) : saverChoice == ZEN_ID ? -1 : saverChoice + 1 < saverCount ? saverChoice + 1 : ZEN_ID;
  saverChoice = next;
  prefs.putChar("saver", saverChoice);
  closeSaver();
  showTag(choiceName(saverChoice));
}

static LGFX_Sprite *liveCanvas() {  // 160x80, made the first time the screensaver is shown
  if (!zenCanvas) {
    zenCanvas = new LGFX_Sprite(&lcd);
    zenCanvas->setColorDepth(16);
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

// ---------------------------------------------------------------- button

static void handleButton() {
  static bool last = false, stable = false, longDone = false;
  static uint32_t changed = 0, singleAt = 0;
  bool raw = digitalRead(BUTTON) == LOW;
  uint32_t now = millis();
  if (raw != last) {
    last = raw;
    changed = now;
  }
  bool edge = false;
  if (now - changed > 25 && raw != stable) {
    stable = raw;
    edge = true;
  }

  if (q.active) {
    if (!armed) {
      if (!stable) armed = true;
      return;
    }
    if (edge && stable) pressedAt = holdStart = now;
    if (edge && !stable && holdStart) {
      uint32_t held = now - pressedAt;
      holdStart = 0;
      if (held < 400) {
        if (tapAt && now - tapAt < 500) {
          tapAt = 0;
          answer("deny");
          return;
        }
        tapAt = now;
      }
    }
    if (holdStart && q.allowable && now - holdStart >= 1200) {
      tapAt = 0;
      answer("allow");
      return;
    }
    if (tapAt && !holdStart && now - tapAt >= 500) {
      tapAt = 0;
      answer("pc");
    }
    return;
  }

  // A tap on the Bluetooth or screensaver page waits a moment: two taps there do something else.
  if (singleAt && now - singleAt > 320) {
    singleAt = 0;
    setPage((page + 1) % PAGE_COUNT);
  }
  if (edge && stable) {
    pressedAt = now;
    longDone = false;
  }
  uint32_t held = stable && pressedAt && !longDone ? now - pressedAt : 0;
  const uint32_t longPress = page == PG_BLUETOOTH ? 4000 : 1500;  // forgetting a computer needs a long, deliberate hold
  if (held > longPress) {
    longDone = true;
    if (page == PG_GARDEN && !garden.planted) {
      if (today) plantSeed();
    } else if (page == PG_BLUETOOTH) {
      bleForget();
    } else {
      rotation = rotation == 1 ? 3 : 1;
      prefs.putUChar("rot", rotation);
      lcd.setRotation(rotation);
      lv_obj_invalidate(lv_scr_act());
    }
  }
  gardenHold = page == PG_GARDEN && !garden.planted && held ? held : 0;
  lv_obj_set_width(btForget, page == PG_BLUETOOTH && held ? min<uint32_t>(W, held * W / 4000) : 0);
  bool tooLong = page == PG_BLUETOOTH && now - pressedAt > 600;  // an unfinished hold is not a tap
  if (edge && !stable && pressedAt && !longDone && !tooLong) {
    quietSince = now;
    if (!lv_obj_has_flag(flashBox, LV_OBJ_FLAG_HIDDEN)) {
      // the answer's flash is still showing
    } else if (recapDue() && page != PG_GARDEN + 100) {
      openRecap();  // the first tap after being away shows the summary
    } else if (!lv_obj_has_flag(recapBox, LV_OBJ_FLAG_HIDDEN)) {
      show(recapBox, false);
    } else if (saverShowing) {
      saverShowing = false;  // the first tap only wakes the screen
    } else if (page == PG_BLUETOOTH || page == PG_SAVER) {
      if (singleAt) {
        singleAt = 0;  // the second tap
        if (page == PG_SAVER) {
          cycleSaverChoice();
        } else {
          pairingUntil = millis() + PAIRING_TIME;
          bleChanged = true;
        }
      } else {
        singleAt = now;
      }
    } else {
      setPage((page + 1) % PAGE_COUNT);
    }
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

static uint16_t shot[W * H];  // what was last sent to the screen, in the order of the panel (byte-swapped)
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
  if (wireless && (p[0] == "KEY" || p[0] == "PUT" || p[0] == "SHOT" || p[0] == "PEEK" || p[0] == "LETTER" || p[0] == "SAVER" || p[0] == "ZEN")) return;
  if (p[0] == "AUTH" && n >= 2) {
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
    snprintf(hello, sizeof(hello), "HELLO companion 1 %d %d up=%lus reset=%d board=dongle ui=lvgl heap=%u pool=%u", sdOk, count,
             (unsigned long)(millis() / 1000), (int)esp_reset_reason(), (unsigned)ESP.getFreeHeap(), (unsigned)pool.free_size);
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
      pushNet();
    }
  } else if (p[0] == "U" && n >= 12) {
    usage.sPct = p[1].toInt();
    usage.sSecs = p[2].toInt();
    usage.wPct = p[3].toInt();
  } else if (p[0] == "F" && n >= 3) {
    fullAt = p[1];
    fullIn = p[2].toInt();
  } else if (p[0] == "R" && n >= 5) {
    workMin = p[1].toInt();
    waitMin = p[2].toInt();
    if (p[3] != dayStrip || p[4].toInt() != daySlot) {
      dayStrip = p[3];
      daySlot = p[4].toInt();
      lv_obj_invalidate(ribbon);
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
    askQuestion(p[1], p[2], p[3], p[4] == "1", p[5].toInt());
  } else if (p[0] == "X" && n >= 2) {
    if (q.active && q.id == p[1]) {
      q.active = false;
      show(ask, false);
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
  } else if (p[0] == "SAVER" && n >= 2) {  // for tests: SAVER choice (-1 all, 0.. a scene, 100 zen). Changes the saved choice.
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
    if (q.active) {
      q.active = false;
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

  prefs.begin("companion");
  rotation = prefs.getUChar("rot", 3);
  lcd.init();
  lcd.setRotation(rotation);
  lcd.fillScreen(TFT_BLACK);
  canvas.setColorDepth(16);
  canvas.createSprite(W, H);
  saverBuf = (uint16_t *)ps_malloc(W * H * 2);

  lv_init();
  static lv_color_t draw[W * H];
  static lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer, draw, NULL, W * H);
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
  SD_MMC.setPins(17, 18, 16, 15, 48, 47);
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
  uint32_t now = millis();
  if (q.active && now - q.start >= q.timeout) answer("pc");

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
    if (!lv_obj_has_flag(flashBox, LV_OBJ_FLAG_HIDDEN) && now >= flashUntil) show(flashBox, false);
    if (q.active) {
      uint32_t elapsed = now - q.start;
      lv_bar_set_value(askLeft, elapsed < q.timeout ? 100 - (uint64_t)elapsed * 100 / q.timeout : 0, LV_ANIM_OFF);
      lv_arc_set_value(askHold, holdStart ? min<uint32_t>(100, (now - holdStart) / 12) : 0);
      lv_obj_set_style_bg_color(lv_obj_get_child(ask, 0), (now / 300) % 2 ? C_YELLOW : lv_color_hex(0xE0B020), 0);
      lv_obj_t *clip = lv_obj_get_parent(askText);
      int lines = (lv_obj_get_height(askText) + LINE - 1) / LINE;
      if (lines > 3) lv_obj_scroll_to_y(clip, min<int>(lines - 3, elapsed / 1500 % (lines - 3 + 1)) * LINE, LV_ANIM_ON);
    }
    if (!q.active && quiet(state) && now - quietSince > SAVER_AFTER && page != PG_SAVER) saverShowing = true;
    if (page == PG_STATUS) updateStatus();
    if (page == PG_MONITOR) updateMonitor();
    if (page == PG_STATS) updateStats();
    if (page == PG_BLUETOOTH) updateBluetooth();
    if (page == PG_GARDEN) {
      paintGardenNow();
      lv_obj_invalidate(gardenImg);
    }
    updateSaver();
  }
  lv_timer_handler();
  delay(4);
}
