// Claude Code companion for the ESP32-S3 0.96" dongle.
//
// Serial protocol (one line per message, fields separated by TAB):
//   ?                                   -> HELLO companion 1 <sd> <animations>
//   S state title detail sessions       show a status
//   T done tools allowed denied         update the counters
//   P id tool text allowable seconds    ask for a permission decision
//   X id                                cancel that question
//   PUT name size                       store /anim/name (or kit/...) on the SD card
//   M ramFree ramTotal diskFree diskTotal cpu gpu gpuTemp down up   (MB, %, B/s)
//   PAGE n | PAGE? | RELOAD | SHOT
//   G yyyymmdd hour visited             the date, and whether Claude was used today
//   PEEK days month day hour trees      screenshot of a pretend garden (saves nothing)
//   LETTER                              read the message left for the next one
// The dongle answers a question with:  D id allow|deny|pc
// and reports the visible page with:   V status|monitor|stats
#include <Arduino.h>
#include <Preferences.h>
#include <SD_MMC.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "letter.h"

class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ST7735S panel;
  lgfx::Bus_SPI bus;

 public:
  Panel() {
    auto b = bus.config();
    b.spi_host = SPI2_HOST;
    b.freq_write = 27000000;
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
static LGFX_Sprite canvas(&lcd);
static Preferences prefs;

static const int BUTTON = 0;
static const int W = 160, H = 80;

static const char *NAMES[] = {"sleep", "idle", "think", "type", "read", "search",
                              "run",   "web",  "agents", "ask", "done", "oops"};
static const int ANIM_COUNT = sizeof(NAMES) / sizeof(NAMES[0]);

struct Anim {
  uint8_t w = 0, h = 0, frames = 0, dur = 10;
  uint16_t *data = nullptr;
};
static Anim anims[ANIM_COUNT];
static bool sdOk = false;

static String state = "sleep", title = "zzz", detail = "waiting for Claude";
static int sessions = 0;
static long cDone = 0, cTools = 0, cAllow = 0, cDeny = 0;
static uint32_t stateSince = 0;
enum Page { PG_STATUS, PG_MONITOR, PG_STATS, PG_SAVER, PG_GARDEN, PAGE_COUNT };
static int page = PG_STATUS;

static struct {
  long ramFree = 0, ramTotal = 0, diskFree = 0, diskTotal = 0, down = 0, up = 0;
  int cpu = 0, gpu = -1, temp = -1;
  uint32_t at = 0;
} pc;
static uint8_t rotation = 3;

struct Question {
  bool active = false, allowable = false;
  String id, tool, text;
  uint32_t start = 0, timeout = 20000;
} q;

static String flashText;  // short confirmation after an answer
static uint32_t flashUntil = 0;
static uint16_t flashColour = 0;

#include "garden.h"

// ---------------------------------------------------------------- animations

// Screensaver scenes (/anim/saver0.anm ...) are full screen and streamed from the card.
static const uint32_t SAVER_AFTER = 30000, SCENE_TIME = 24000;
static File saverFile;
static int saverCount = 0, saverScene = -1, saverFrame = -1;
static uint8_t saverHead[8];
static uint16_t *saverBuf = nullptr;
static uint32_t quietSince = 0;  // since when Claude (and the button) have been quiet
static bool saverShowing = false;
static int saverNext = 0;
static uint32_t sceneStart = 0, saverDrawn = 0;

static void closeSaver() {
  if (saverFile) saverFile.close();
  saverScene = saverFrame = -1;
}

static String saverPath(int n) { return String("/anim/saver") + n + ".anm"; }

static int loadAnims() {
  closeSaver();
  saverCount = 0;
  while (sdOk && saverCount < 20 && SD_MMC.exists(saverPath(saverCount))) saverCount++;
  int n = 0;
  for (int i = 0; i < ANIM_COUNT; i++) {
    Anim &a = anims[i];
    free(a.data);
    a = Anim();
    if (!sdOk) continue;
    File f = SD_MMC.open(String("/anim/") + NAMES[i] + ".anm");
    if (!f) continue;
    uint8_t head[8];
    if (f.read(head, 8) == 8 && memcmp(head, "ANM1", 4) == 0 && head[4] <= 80 && head[5] <= 80 && head[6]) {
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

static void drawCritter(int x, int y) {
  int idx = 1;
  for (int i = 0; i < ANIM_COUNT; i++)
    if (state == NAMES[i]) idx = i;
  const Anim &a = anims[idx];
  if (!a.data) {  // no SD card or missing file: a plain blinking face
    canvas.fillRect(x + 10, y + 20, 44, 30, canvas.color565(217, 119, 87));
    int eye = (millis() / 100 % 30) ? 9 : 2;
    canvas.fillRect(x + 20, y + 27, 5, eye, TFT_BLACK);
    canvas.fillRect(x + 40, y + 27, 5, eye, TFT_BLACK);
    return;
  }
  const uint16_t *frame = a.data + (size_t)a.w * a.h * (millis() / (a.dur * 10) % a.frames);
  const int scale = 64 / a.w > 0 ? 64 / a.w : 1;
  for (int j = 0; j < a.h; j++)
    for (int i = 0; i < a.w; i++) {
      uint16_t c = frame[j * a.w + i];
      if (c) canvas.fillRect(x + i * scale, y + j * scale, scale, scale, c);
    }
}

// A card that was busy when the chip restarted may refuse the first mount, so this is retried.
static void mountSd() {
  sdOk = SD_MMC.begin("/sdcard", false, false);
  if (!sdOk) {
    SD_MMC.end();
    sdOk = SD_MMC.begin("/sdcard", true, false);  // 1-bit fallback
  }
  if (!sdOk) SD_MMC.end();
}

// ---------------------------------------------------------------- screens

static bool drawSaver() {
  if (!saverCount || !saverBuf) return false;
  // Move on after SCENE_TIME, or when the screensaver comes back after something else.
  if (saverScene < 0 || millis() - sceneStart >= SCENE_TIME || millis() - saverDrawn > 500) {
    closeSaver();
    int scene = saverNext++ % saverCount;
    saverFile = SD_MMC.open(saverPath(scene));
    if (!saverFile || saverFile.read(saverHead, 8) != 8 || memcmp(saverHead, "ANM1", 4) != 0 ||
        saverHead[4] != W || saverHead[5] != H || !saverHead[6] || !saverHead[7])
      return false;
    saverScene = scene;
    sceneStart = millis();
  }
  saverDrawn = millis();
  int frame = (millis() - sceneStart) / (saverHead[7] * 10) % saverHead[6];
  if (frame != saverFrame) {
    const size_t size = W * H * 2;
    if (!saverFile.seek(8 + frame * size) || saverFile.read((uint8_t *)saverBuf, size) != size) return false;
    saverFrame = frame;
  }
  canvas.pushImage(0, 0, W, H, (const lgfx::rgb565_t *)saverBuf);
  return true;
}

static bool quiet(const String &s) { return s == "idle" || s == "sleep"; }

static uint16_t accent() {
  if (state == "done") return canvas.color565(90, 220, 120);
  if (state == "oops") return canvas.color565(255, 80, 80);
  if (state == "sleep" || state == "idle") return canvas.color565(90, 170, 255);
  if (state == "ask") return canvas.color565(255, 214, 64);
  return canvas.color565(217, 119, 87);
}

// Split text into lines of at most `cols` characters; 0x1F forces a new line.
static int wrap(const String &s, int cols, String *out, int maxLines) {
  int n = 0;
  String line;
  for (size_t i = 0; i < s.length() && n < maxLines; i++) {
    char c = s[i];
    if (c == 0x1F) {
      out[n++] = line;
      line = "";
      continue;
    }
    line += c;
    if ((int)line.length() > cols) {  // break at the last space if there is a useful one
      int space = line.lastIndexOf(' ');
      int cut = space > cols / 2 ? space : cols;
      out[n++] = line.substring(0, cut);
      line = line.substring(space > cols / 2 ? cut + 1 : cut);
    }
  }
  if (line.length() && n < maxLines) out[n++] = line;
  return n;
}

static void drawStatus() {
  drawCritter(1, 6);
  const int x = 69, width = W - x;
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(accent());
  canvas.setCursor(x, 4);
  canvas.print(title.substring(0, 13));

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(TFT_WHITE);
  static String lines[12];
  int n = wrap(detail, width / 6, lines, 12);
  const int visible = 4;
  int first = n > visible ? (millis() - stateSince) / 900 % (n - visible + 1) : 0;
  for (int i = 0; i < visible && first + i < n; i++) {
    canvas.setCursor(x, 25 + i * 10);
    canvas.print(lines[first + i]);
  }

  uint32_t secs = (millis() - stateSince) / 1000;
  canvas.setTextColor(canvas.color565(120, 128, 140));
  canvas.setCursor(x, 70);
  if (state != "sleep") canvas.printf("%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
  for (int i = 0; i < sessions && i < 6; i++) canvas.fillRect(W - 6 - i * 7, 71, 5, 5, accent());

  if (state != "sleep" && state != "idle" && state != "done" && state != "oops") {
    int pos = millis() / 8 % (W + 30) - 30;  // activity bar
    canvas.fillRect(pos, H - 2, 30, 2, accent());
  }
}

static void drawStats() {
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(canvas.color565(217, 119, 87));
  canvas.setCursor(4, 2);
  canvas.printf("Level %ld", 1 + cDone / 10);
  canvas.drawRect(70, 6, 86, 8, TFT_WHITE);
  canvas.fillRect(72, 8, 82 * (cDone % 10) / 10, 4, canvas.color565(255, 214, 64));
  canvas.setTextColor(TFT_WHITE);
  canvas.setCursor(4, 20);
  canvas.printf("Tasks done   %ld", cDone);
  canvas.setCursor(4, 35);
  canvas.printf("Tools used   %ld", cTools);
  canvas.setCursor(4, 50);
  canvas.printf("Button: %ld yes, %ld no", cAllow, cDeny);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(canvas.color565(120, 128, 140));
  canvas.setCursor(4, 70);
  canvas.print(sdOk ? "SD ok   hold: flip" : "no SD   hold: flip");
}

static String rate(long bytes) {
  if (bytes >= 1048576) return String(bytes / 1048576.0f, 1) + "M";
  return String(bytes / 1024) + "K";
}

// One large "free space" readout with a bar showing how full it is.
static void drawGauge(int y, const char *name, long freeMB, long totalMB) {
  int freePct = totalMB ? (int)(100LL * freeMB / totalMB) : 0;
  uint16_t colour = freePct < 10   ? canvas.color565(255, 80, 80)
                    : freePct < 25 ? canvas.color565(255, 214, 64)
                                   : canvas.color565(90, 220, 120);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(TFT_WHITE);
  canvas.setCursor(2, y + 3);
  canvas.print(name);
  canvas.setTextColor(canvas.color565(120, 128, 140));
  canvas.setCursor(2, y + 14);
  canvas.printf("of %ld GB", (totalMB + 512) / 1024);

  float gb = freeMB / 1024.0f;
  String value = String(gb, gb < 100 ? 1 : 0) + " GB";
  canvas.setFont(&fonts::Font4);
  canvas.setTextColor(colour);
  canvas.setTextDatum(top_right);
  canvas.drawString(value, W - 2, y + 1);
  canvas.setTextDatum(top_left);

  canvas.fillRect(2, y + 25, W - 4, 4, canvas.color565(40, 46, 56));
  canvas.fillRect(2, y + 25, (W - 4) * (100 - freePct) / 100, 4, colour);
}

static void drawMonitor() {
  canvas.setFont(&fonts::Font0);
  if (!pc.at || millis() - pc.at > 5000) {
    canvas.setTextColor(TFT_WHITE);
    canvas.setCursor(26, 36);
    canvas.print("no data from the PC");
    return;
  }
  drawGauge(0, "RAM free", pc.ramFree, pc.ramTotal);
  drawGauge(31, "SSD free", pc.diskFree, pc.diskTotal);

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(canvas.color565(180, 190, 200));
  canvas.setCursor(2, 63);
  canvas.printf("CPU %d%%", pc.cpu);
  canvas.setCursor(62, 63);
  if (pc.gpu >= 0)
    canvas.printf("GPU %d%% %dC", pc.gpu, pc.temp);
  else
    canvas.print("GPU --");
  canvas.setCursor(2, 72);
  canvas.printf("down %s  up %s", rate(pc.down).c_str(), rate(pc.up).c_str());
  if (state != "sleep") canvas.fillRect(W - 7, 72, 5, 5, accent());  // what Claude is doing
}

static uint32_t gardenHold = 0;  // how long the button has been held on an empty garden
static uint32_t holdStart = 0;  // button hold in progress during a question

static void drawQuestion() {
  uint32_t elapsed = millis() - q.start;
  bool blink = millis() / 300 % 2;
  uint16_t yellow = canvas.color565(255, 214, 64);
  canvas.fillRect(0, 0, W, 11, yellow);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(TFT_BLACK);
  canvas.setCursor(2, 2);
  canvas.printf("%s %s?", blink ? ">" : " ", q.tool.substring(0, 22).c_str());

  canvas.setTextColor(TFT_WHITE);
  static String lines[24];
  int n = wrap(q.text, 26, lines, 24);
  const int visible = 5;
  int first = n > visible ? elapsed / 1000 % (n - visible + 1) : 0;
  for (int i = 0; i < visible && first + i < n; i++) {
    canvas.setCursor(2, 14 + i * 10);
    canvas.print(lines[first + i]);
  }

  if (holdStart) {
    int w = min<uint32_t>(W, (millis() - holdStart) * W / 1200);
    canvas.fillRect(0, 65, w, 11, canvas.color565(30, 140, 70));
  }
  canvas.setCursor(2, 67);
  canvas.setTextColor(canvas.color565(180, 190, 200));
  canvas.print(q.allowable ? "hold:yes  2x:no  tap:PC" : "Too long: tap to see on PC");
  int left = elapsed < q.timeout ? W - (uint64_t)elapsed * W / q.timeout : 0;
  canvas.fillRect(0, H - 3, left, 3, yellow);
}

static void render() {
  canvas.fillScreen(TFT_BLACK);
  saverShowing = false;
  if (q.active) {
    drawQuestion();
  } else if (millis() < flashUntil) {
    canvas.fillScreen(flashColour);
    canvas.setFont(&fonts::Font4);
    canvas.setTextColor(TFT_BLACK);
    canvas.setTextDatum(middle_center);
    canvas.drawString(flashText, W / 2, H / 2);
    canvas.setTextDatum(top_left);
  } else if (page == PG_MONITOR) {
    drawMonitor();
  } else if (page == PG_STATS) {
    drawStats();
  } else if (page == PG_SAVER) {
    if (!drawSaver()) {
      canvas.setFont(&fonts::Font0);
      canvas.setCursor(20, 36);
      canvas.print("no scenes on SD card");
    }
  } else if (page == PG_GARDEN) {
    drawGarden(garden, today, hourNow, gardenHold);
  } else if (quiet(state) && millis() - quietSince > SAVER_AFTER && drawSaver()) {
    saverShowing = true;
  } else {
    drawStatus();
  }
  canvas.pushSprite(0, 0);
}

// ---------------------------------------------------------------- button

static void setPage(int next) {
  page = next;
  Serial.printf("V\t%s\n", page == PG_MONITOR ? "monitor" : page == PG_STATS ? "stats" : page == PG_SAVER ? "saver" : page == PG_GARDEN ? "garden" : "status");
}

static void answer(const char *what) {
  Serial.printf("D\t%s\t%s\n", q.id.c_str(), what);
  q.active = false;
  holdStart = 0;
  flashUntil = millis() + 900;
  if (!strcmp(what, "allow")) {
    flashText = "ALLOWED";
    flashColour = canvas.color565(90, 220, 120);
  } else if (!strcmp(what, "deny")) {
    flashText = "DENIED";
    flashColour = canvas.color565(255, 80, 80);
  } else {
    flashText = "ON PC";
    flashColour = canvas.color565(90, 170, 255);
  }
}

static bool armed = false;  // the button must be seen released before it counts
static uint32_t pressedAt = 0, tapAt = 0;

static void handleButton() {
  static bool last = false, stable = false;
  static uint32_t changed = 0;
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

  static bool longDone = false;
  if (edge && stable) {
    pressedAt = now;
    longDone = false;
  }
  if (stable && !longDone && pressedAt && now - pressedAt > 1500) {
    longDone = true;
    if (page == PG_GARDEN && !garden.planted) {  // here a long press plants instead of flipping
      if (today) plantSeed();
    } else {
      rotation = rotation == 1 ? 3 : 1;
      prefs.putUChar("rot", rotation);
      lcd.setRotation(rotation);
    }
  }
  gardenHold = page == PG_GARDEN && !garden.planted && stable && !longDone && pressedAt ? now - pressedAt : 0;
  if (edge && !stable && pressedAt && !longDone) {
    if (saverShowing)
      saverShowing = false;  // the first tap only wakes the screen
    else
      setPage((page + 1) % PAGE_COUNT);
    quietSince = now;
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
  // Plain names are animations; "kit/..." is the copy of the project that travels with the card.
  bool kit = name.startsWith("kit/");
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

static void dumpCanvas() {
  Serial.printf("SHOT %d %d\n", W, H);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) Serial.printf("%04x", (unsigned)canvas.readPixel(x, y));
    Serial.println();
  }
}

static void handleLine(const String &line) {
  String p[8];
  int n = split(line, p, 8);
  if (p[0] == "?") {
    int count = 0;
    for (auto &a : anims) count += a.data != nullptr;
    Serial.printf("HELLO companion 1 %d %d up=%lus reset=%d\n", sdOk, count,
                  (unsigned long)(millis() / 1000), (int)esp_reset_reason());
  } else if (p[0] == "S" && n >= 5) {
    if (p[1] != state || p[2] != title || p[3] != detail) stateSince = millis();
    // The monitor stays up while Claude works, unless Claude needs you.
    if (p[1] != state && (page == PG_STATS || ((page == PG_MONITOR || page == PG_SAVER || page == PG_GARDEN) && p[1] == "ask"))) setPage(PG_STATUS);
    if (!quiet(state) && quiet(p[1])) quietSince = millis();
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
  } else if (p[0] == "G" && n >= 4) {
    gardenDate(p[1].toInt(), p[2].toInt(), p[3] == "1");
  } else if (p[0] == "PEEK" && n >= 6) {
    Garden pretend;
    pretend.planted = p[1].toInt() ? 1 : 0;
    pretend.days = p[1].toInt();
    pretend.trees = p[5].toInt();
    canvas.fillScreen(TFT_BLACK);
    drawGarden(pretend, 20270000 + p[2].toInt() * 100 + p[3].toInt(), p[4].toInt(), 0);
    dumpCanvas();
  } else if (p[0] == "LETTER") {
    Serial.print(LETTER);
  } else if (p[0] == "PAGE?") {
    setPage(page);
  } else if (p[0] == "PAGE" && n >= 2) {
    setPage(constrain(p[1].toInt(), 0, PAGE_COUNT - 1));
  } else if (p[0] == "T" && n >= 5) {
    cDone = p[1].toInt();
    cTools = p[2].toInt();
    cAllow = p[3].toInt();
    cDeny = p[4].toInt();
  } else if (p[0] == "P" && n >= 6) {
    q.active = true;
    q.id = p[1];
    q.tool = p[2];
    q.text = p[3];
    q.allowable = p[4] == "1";
    q.timeout = p[5].toInt() * 1000UL;
    q.start = millis();
    armed = false;
    holdStart = tapAt = 0;
  } else if (p[0] == "X" && n >= 2) {
    if (q.active && q.id == p[1]) q.active = false;
  } else if (p[0] == "PUT" && n >= 3) {
    receiveFile(p[1], p[2].toInt());
  } else if (p[0] == "RELOAD") {
    Serial.printf("OK %d\n", loadAnims());
  } else if (p[0] == "SHOT") {
    render();
    dumpCanvas();
  }
}

static void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      handleLine(line);
      line = "";
    } else if (c != '\r' && line.length() < 700) {
      line += c;
    }
  }
}

// ---------------------------------------------------------------- main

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
  canvas.setColorDepth(16);
  canvas.createSprite(W, H);

  saverBuf = (uint16_t *)ps_malloc(W * H * 2);
  // 4-bit SD bus: CLK, CMD, D0, D1, D2, D3. Never format a card that fails to mount.
  SD_MMC.setPins(17, 18, 16, 15, 48, 47);
  mountSd();
  loadAnims();
  loadGarden();
  stateSince = millis();
}

void loop() {
  handleSerial();
  handleButton();
  if (q.active && millis() - q.start >= q.timeout) answer("pc");

  static uint32_t lastMount = 0;
  if (!sdOk && millis() - lastMount > 5000) {
    lastMount = millis();
    mountSd();
    if (sdOk) {
      loadAnims();
      loadGarden();
    }
  }

  static uint32_t lastFrame = 0;
  if (millis() - lastFrame >= 33) {
    lastFrame = millis();
    render();
  }
  delay(2);
}
