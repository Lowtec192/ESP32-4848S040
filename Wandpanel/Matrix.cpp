// Matrix-Regen: Netz (UDP-Multicast/Broadcast) und Anzeige.
// Gezeichnet wird zellenweise direkt in den Bildspeicher des Displays (an LVGL vorbei);
// LVGL zeigt dabei nur einen schwarzen Bildschirm. Übermalt LVGL etwas, meldet flushCb
// den Bereich (onFlush), die Zellen dort werden im nächsten Bild neu gezeichnet.
#include "Matrix.h"
#include "config.h"       // vor MatrixCore.h: legt die Bildschirmgröße fest
#include "MatrixCore.h"
#include "Settings.h"
#include "Snap.h"
#include "Board.h"
#include "Gui.h"
#include "Boot.h"
#include "Sd.h"
#include "GuiInternal.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <lvgl.h>
#include <sys/time.h>
#include <vector>

namespace Matrix {

static const IPAddress MX_GROUP(239, 255, 77, 1);
static const uint16_t MX_PORT = 7701;
static const uint32_t FRAME_MS = 40;   // 25 Bilder/s

// ---------------- Zustand ----------------
struct Run {
  bool on = false;
  char id[9] = "";
  int64_t t0 = 0;            // Unix-ms (epoch) oder millis()-Zeit (ohne gültige Uhr)
  bool epoch = true;
  MxRun m;
  String src;
  bool saver = false;        // als Bildschirmschoner gestartet
  bool saverAll = false;     // ... und an alle gesendet
  uint32_t fadeStart = 0;    // Stopp läuft (Ausblenden)
  uint16_t fadeMs = 0;
  uint32_t beatAt = 0;       // letzter Takt
  uint8_t beatLvl = 0;
  uint32_t peakAt = 0;
  bool clock = false;        // Uhr aus Matrix-Zeichen (nur hier, Bildschirmschoner)
};
static Run run;

// Zustand je Zelle (nur so groß wie das Raster, ein Speicherblock)
struct Cells {
  MxFrame fr;
  uint32_t *color;
  uint8_t *glyph;    // 255 = leer
  uint8_t *bright;
  uint8_t *head;
  uint8_t *dirty;    // in diesem Bild neu zu zeichnen
  uint8_t *kind;     // Uhr: 0 = außen, 1 = innen, 2 = Rand/Streifen
  int n;
};
static Cells *cells = nullptr;
#define frame (cells->fr)

// Uhr aus Matrix-Zeichen: Form der Uhrzeit und Streifen mit Datum/Wert
static const int OV_Y = 292, OV_H = 100, CLOCK_CY = 178;
static uint8_t *clkMask = nullptr;      // Bildschirmgröße
static uint32_t *clkOvl = nullptr;      // volle Breite x OV_H, ARGB8888
static lv_obj_t *clkCanvas = nullptr;
static String clkTime, clkDate, clkVal;
static uint32_t clkCheck = 0;
static lv_obj_t *scr = nullptr, *prevScr = nullptr;
static uint32_t lastFrame = 0;
// Messung für die Weboberfläche: Bilder je Sekunde und Rechenzeit je Bild
static uint32_t statT0 = 0, statFrames = 0, statUs = 0;
static float statFps = 0, statMs = 0;

static WiFiUDP udp;
static bool udpOpen = false;
static uint32_t lastHello = 0;
static bool helloDue = true;

struct Pending { String json; uint32_t at; };
static std::vector<Pending> pending;   // Wiederholungen (0, 150, 300 ms)

static String seen[8];                 // zuletzt gesehene ids (start/stop getrennt markiert)
static uint8_t seenPos = 0;

struct Peer { String src, kind, grp, ver, ip; uint32_t last; };
static std::vector<Peer> peers;

// ---------------- Zeit ----------------
static bool timeValid() { return time(nullptr) > 1704067200;  /* ab 2024 */ }
static int64_t epochMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
static int64_t runNow() { return run.epoch ? epochMs() : (int64_t)millis(); }

// ---------------- Senden ----------------
static void sendRaw(const String &js) {
  if (!udpOpen) return;
  IPAddress to = settings.mxBroadcast ? WiFi.broadcastIP() : MX_GROUP;
  if (!udp.beginPacket(to, MX_PORT)) return;
  udp.write((const uint8_t *)js.c_str(), js.length());
  udp.endPacket();
}

static void baseFields(JsonDocument &d, const char *cmd) {
  d["p"] = "mx";
  d["v"] = 1;
  d["cmd"] = cmd;
  if (settings.mxNet.length()) d["net"] = settings.mxNet;
}

static void sendRepeated(JsonDocument &d) {
  String js;
  serializeJson(d, js);
  uint32_t now = millis();
  for (int i = 0; i < 3; i++) pending.push_back({js, now + i * 150});
}

static void sendHello() {
  JsonDocument d;
  baseFields(d, "hello");
  d["src"] = settings.effectiveHostname();
  d["kind"] = "wandpanel";
  d["grp"] = settings.mxGroup.length() ? settings.mxGroup : String("*");
  d["ver"] = FW_VERSION;
  String js;
  serializeJson(d, js);
  sendRaw(js);
}

static void randomId(char *out) { snprintf(out, 9, "%08lx", (unsigned long)esp_random()); }

static bool wasSeen(const String &key) {
  for (auto &s : seen)
    if (s == key) return true;
  seen[seenPos] = key;
  seenPos = (seenPos + 1) % 8;
  return false;
}

// ---------------- Anzeige ----------------
// Arbeitsspeicher während eines Durchlaufs: Zellen, Zeilenpuffer und der Zeichensatz liegen im
// internen RAM (deutlich schneller als PSRAM, den sich der Regen sonst mit der Bildausgabe teilt).
static uint16_t *rowBuf = nullptr;      // eine Zeichenzeile
static uint8_t *glyphRam = nullptr;     // Zeichensatz der gewählten Größe
static MxGrid gridRam;                  // Raster mit Zeiger auf glyphRam

// im internen RAM, solange danach noch genug für WLAN, Webserver und Update frei bleibt, sonst im PSRAM
static const size_t KEEP_FREE = 28 * 1024;
static void *fastAlloc(size_t n) {
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > n + KEEP_FREE &&
      heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) > n + 1024) {
    void *p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (p) return p;
  }
  return heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
}

static void freeWork() {
  if (cells) { heap_caps_free(cells); cells = nullptr; }
  if (rowBuf) { heap_caps_free(rowBuf); rowBuf = nullptr; }
  if (glyphRam) { heap_caps_free(glyphRam); glyphRam = nullptr; }
}

// Arbeitsspeicher für ein Raster: Zellen, Zeilenpuffer, Zeichensatz (in dieser Reihenfolge wichtig)
static bool allocWork(const MxGrid &g) {
  freeWork();
  int n = g.cols * g.rows;
  size_t sz = sizeof(Cells) + (size_t)n * (4 + 4 + 1 + 1 + 1 + 1 + 1 + 1 + 1);
  uint8_t *p = (uint8_t *)fastAlloc(sz);
  if (!p) return false;
  cells = (Cells *)p;
  p += (sizeof(Cells) + 3) & ~3;
  cells->n = n;
  cells->fr.key = (uint32_t *)p; p += n * 4;
  cells->color = (uint32_t *)p; p += n * 4;
  cells->fr.bright = p; p += n;
  cells->fr.head = p; p += n;
  cells->fr.n = n;
  cells->glyph = p; p += n;
  cells->bright = p; p += n;
  cells->head = p; p += n;
  cells->dirty = p; p += n;
  cells->kind = p;
  memset(cells->kind, 0, n);
  rowBuf = (uint16_t *)fastAlloc(SCREEN_W * g.ch * 2);
  if (!rowBuf) {
    freeWork();
    return false;
  }
  gridRam = g;
  size_t gn = (size_t)MX_GLYPHS * g.bytes;   // Zeichensatz aus dem Flash ins interne RAM (nur wenn Platz)
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > gn + KEEP_FREE)
    glyphRam = (uint8_t *)heap_caps_malloc(gn, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (glyphRam) {
    memcpy(glyphRam, g.glyphs, gn);
    gridRam.glyphs = glyphRam;
  }
  Serial.printf("[matrix] Speicher: Zellen %s, Zeichensatz %s, intern frei %u\n",
                esp_ptr_internal(cells) ? "intern" : "PSRAM", glyphRam ? "intern" : "Flash",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

static void showScreen() {
  if (!scr) {
    scr = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  }
  if (lv_screen_active() != scr) {
    prevScr = lv_screen_active();
    Gui::closeOverlays();
    lv_screen_load(scr);
  }
  frame.reset();   // alles neu zeichnen, sobald LVGL den schwarzen Bildschirm ausgegeben hat
}

static void endRun(const char *why) {
  if (!run.on) return;
  Serial.printf("[matrix] Ende (%s)\n", why);
  bool wasSaver = run.saver;
  run.on = false;
  run.saver = run.saverAll = false;
  if (scr && lv_screen_active() == scr) {
    if (prevScr && lv_obj_is_valid(prevScr)) lv_screen_load(prevScr);
    else Gui::showMain();
  }
  prevScr = nullptr;
  if (scr) {
    lv_obj_delete(scr);   // löscht auch die Leinwand für Datum/Wert
    scr = nullptr;
    clkCanvas = nullptr;
  }
  if (clkMask) { heap_caps_free(clkMask); clkMask = nullptr; }
  if (clkOvl) { heap_caps_free(clkOvl); clkOvl = nullptr; }
  freeWork();
  if (!wasSaver) Gui::wake();   // danach normal weiter, nicht sofort Bildschirmschoner
}

static uint32_t colorOf(const String &c) {
  if (c.length() == 7 && c[0] == '#') return strtoul(c.c_str() + 1, nullptr, 16);
  return 0x00ff41;
}

// Durchlauf beginnen (eigener oder empfangener Start)
static void beginRun(const char *id, int64_t t0, bool epoch, const Params &p, const String &src, bool saver,
                     bool clock = false) {
  if (run.on && !run.saver && saver) return;   // läuft schon ein „echter“ Durchlauf: Schoner nicht dazwischen
  const MxGrid &want = MX_GRIDS[settings.mxSize < 3 ? settings.mxSize : 1];
  bool keep = run.on && cells && gridRam.cw == want.cw;   // läuft schon mit gleicher Größe: Speicher behalten
  if (!keep && !allocWork(want)) {
    Serial.println("[matrix] kein Speicher");
    return;
  }
  Boot::abort();
  if (!saver) Gui::wake();   // weckt auf; ein laufender Schoner-Regen wird dabei beendet
  run = Run();
  run.on = true;
  strlcpy(run.id, id, sizeof(run.id));
  run.t0 = t0;
  run.epoch = epoch;
  run.m.seed = 0;
  run.src = src;
  run.saver = saver;
  run.m.dur = p.dur;
  run.m.spd = constrain(p.spd, 25, 400);
  run.m.dens = constrain(p.dens, 1, 100);
  uint32_t c = colorOf(p.col);
  run.m.r = c >> 16;
  run.m.g = (c >> 8) & 0xff;
  run.m.b = c & 0xff;
  run.m.grid = &gridRam;
  run.clock = clock;
  run.m.field = clock;
  mx_set_text(run.m, clock ? "" : p.txt.c_str());
  if (clock) {
    clkTime = clkDate = clkVal = "\x01";   // Form und Streifen beim ersten Bild aufbauen
    clkCheck = 0;
  }
  showScreen();
  Events::add("Matrix-Regen gestartet (%s)", src.length() ? src.c_str() : "?");
  Serial.printf("[matrix] Start id=%s dur=%lu spd=%d dens=%d src=%s\n", run.id, (unsigned long)p.dur, run.m.spd,
                run.m.dens, src.c_str());
}

static void beginFade(uint16_t ms) {
  if (!run.on || run.fadeStart) return;
  run.fadeStart = millis() | 1;
  run.fadeMs = ms ? ms : 1;
}

// ---------------- Empfang ----------------
static Params paramsFrom(JsonObjectConst o) {
  Params p;
  p.dur = o["dur"] | 0;
  p.spd = o["spd"] | 100;
  p.dens = o["dens"] | 60;
  p.col = o["col"] | "#00ff41";
  p.txt = o["txt"] | "";
  return p;
}

static void handle(JsonObjectConst o, const IPAddress &from) {
  if (strcmp(o["p"] | "", "mx") != 0 || (o["v"] | 0) != 1) return;
  const char *net = o["net"] | "";
  if (strcmp(net, settings.mxNet.c_str()) != 0) return;   // ohne eigenen Namen nur Pakete ohne net
  const char *cmd = o["cmd"] | "";
  if (!strcmp(cmd, "hello")) {
    String src = o["src"] | "";
    if (!src.length()) return;
    for (auto &p : peers)
      if (p.src == src) {
        p.kind = o["kind"] | ""; p.grp = o["grp"] | ""; p.ver = o["ver"] | ""; p.ip = from.toString();
        p.last = millis();
        return;
      }
    if (peers.size() < 24) peers.push_back({src, o["kind"] | "", o["grp"] | "", o["ver"] | "", from.toString(), millis()});
    return;
  }
  const char *id = o["id"] | "";
  if (!strcmp(cmd, "start")) {
    const char *grp = o["grp"] | "*";
    if (strcmp(grp, "*") != 0 && (!settings.mxGroup.length() || settings.mxGroup != grp)) return;
    if (!*id || wasSeen(String("s") + id)) return;
    if (!settings.mxEnabled) return;
    Params p = paramsFrom(o);
    uint32_t seed = o["seed"] | 0u;
    int64_t t0 = o["t0"] | (int64_t)0;
    bool epoch = timeValid();
    if (epoch) {
      int64_t t = epochMs() - t0;
      if (p.dur && t > (int64_t)p.dur * 1000) return;   // schon vorbei
    } else {
      t0 = (int64_t)millis() + 500;
    }
    beginRun(id, t0, epoch, p, o["src"] | "", false);
    run.m.seed = seed;
  } else if (!strcmp(cmd, "stop")) {
    if (!*id || wasSeen(String("x") + id)) return;
    if (!run.on || (strcmp(id, "*") != 0 && strcmp(id, run.id) != 0)) return;
    beginFade(o["fade"] | 1000);
  } else if (!strcmp(cmd, "beat")) {
    if (!run.on || strcmp(id, run.id) != 0) return;
    run.beatAt = millis();
    run.beatLvl = o["lvl"] | 0;
    if ((o["pk"] | 0) == 1) run.peakAt = millis() | 1;
  }
}

static void netLoop() {
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !udpOpen) {
    udpOpen = udp.beginMulticast(MX_GROUP, MX_PORT);
    Serial.printf("[matrix] UDP %s (Port %u)\n", udpOpen ? "bereit" : "FEHLER", MX_PORT);
    helloDue = true;
  } else if (!up && udpOpen) {
    udp.stop();
    udpOpen = false;
  }
  if (!udpOpen) return;
  for (int i = 0; i < 4; i++) {   // höchstens 4 Pakete je Durchgang
    int n = udp.parsePacket();
    if (n <= 0) break;
    char buf[520];
    int len = udp.read(buf, sizeof(buf) - 1);
    if (n > 512 || len <= 0) continue;
    buf[len] = 0;
    JsonDocument d;
    if (deserializeJson(d, buf, len)) continue;
    handle(d.as<JsonObjectConst>(), udp.remoteIP());
  }
  uint32_t now = millis();
  for (size_t i = 0; i < pending.size();) {
    if ((int32_t)(now - pending[i].at) >= 0) {
      sendRaw(pending[i].json);
      pending.erase(pending.begin() + i);
    } else {
      i++;
    }
  }
  if (helloDue || now - lastHello > 60000) {
    helloDue = false;
    lastHello = now;
    sendHello();
  }
  for (size_t i = 0; i < peers.size();)
    if (now - peers[i].last > 200000) peers.erase(peers.begin() + i);
    else i++;
}

// ---------------- Bild ----------------
// Inhalt jeder Zelle (Zeichen und Farbe) und geänderte Spalten je Zeile:
// geänderte Spalten je Zeile
static int8_t dirtyMin[MX_MAXH], dirtyMax[MX_MAXH];

static inline int glyphOf(int i) { return cells->glyph[i] == 255 ? -1 : cells->glyph[i]; }

static void drawCell(int c, int r, uint16_t *out, int stride, bool clock) {
  const MxGrid &g = *run.m.grid;
  int i = r * g.cols + c;
  if (clock) {
    uint8_t k = cells->kind[i];
    if (k == 2) {
      mx_draw_cell_clock(run.m, out, stride, c * g.cw, r * g.ch, glyphOf(i), cells->bright[i], cells->head[i], 256,
                         clkMask, clkOvl, OV_Y, OV_H);
    } else {
      uint16_t lut[16];
      mx_clock_lut(run.m, cells->bright[i], cells->head[i], 256, k == 1, lut);
      mx_draw_cell_lut(g, out, stride, glyphOf(i), lut);
    }
  } else {
    uint32_t col = cells->color[i];
    mx_draw_cell(g, out, stride, glyphOf(i), col >> 16, (col >> 8) & 0xff, col & 0xff);
  }
}

// Geänderte Zellen ausgeben: je Zeile zusammenhängende Stücke (kleine Lücken werden mitgenommen),
// das Zurückschreiben des Caches erfolgt einmal am Ende (startWrite/endWrite).
static void flushRows() {
  if (!rowBuf || !cells) return;
  const MxGrid &g = *run.m.grid;
  bool clock = run.clock && clkMask;
  Board::gfx->startWrite();
  for (int r = 0; r < g.rows; r++) {
    if (dirtyMax[r] < dirtyMin[r]) continue;
    const uint8_t *d = cells->dirty + r * g.cols;
    int c = dirtyMin[r];
    while (c <= dirtyMax[r]) {
      if (!d[c]) { c++; continue; }
      int c1 = c, c2 = c;
      for (int k = c + 1; k <= dirtyMax[r]; k++) {   // bis zu 2 unveränderte Zellen dazwischen mitnehmen
        if (d[k]) c2 = k;
        else if (k - c2 > 2) break;
      }
      int w = (c2 - c1 + 1) * g.cw;
      for (int k = c1; k <= c2; k++) drawCell(k, r, rowBuf + (k - c1) * g.cw, w, clock);
      Board::gfx->draw16bitRGBBitmap(c1 * g.cw, r * g.ch, rowBuf, w, g.ch);
      c = c2 + 1;
    }
  }
  Board::gfx->endWrite();
}

// Uhr aus Matrix-Zeichen: Form und Streifen neu, wenn sich Uhrzeit, Datum oder Wert ändern
static void clockUpdate() {
  if (!run.clock || millis() - clkCheck < 1000) return;
  clkCheck = millis();
  String tm, date, val;
  uint32_t accent = 0x7ac143;
  Gui::saverInfo(tm, date, val, accent);
  bool changed = false;
  if (tm != clkTime) {
    if (!clkMask) clkMask = (uint8_t *)heap_caps_malloc(SCREEN_W * SCREEN_H, MALLOC_CAP_SPIRAM);
    if (clkMask) mx_clock_mask(clkMask, tm.c_str(), CLOCK_CY);
    clkTime = tm;
    changed = true;
  }
  if (date != clkDate || val != clkVal) {
    if (!clkOvl) clkOvl = (uint32_t *)heap_caps_malloc(SCREEN_W * OV_H * 4, MALLOC_CAP_SPIRAM);
    if (clkOvl && scr) {
      if (!clkCanvas) {
        clkCanvas = lv_canvas_create(scr);
        lv_obj_add_flag(clkCanvas, LV_OBJ_FLAG_HIDDEN);   // nur als Zeichenfläche, nicht anzeigen
      }
      lv_canvas_set_buffer(clkCanvas, clkOvl, SCREEN_W, OV_H, LV_COLOR_FORMAT_ARGB8888);
      lv_canvas_fill_bg(clkCanvas, lv_color_hex(0), LV_OPA_TRANSP);
      lv_layer_t layer;
      lv_canvas_init_layer(clkCanvas, &layer);
      lv_draw_label_dsc_t d;
      lv_draw_label_dsc_init(&d);
      d.font = &font_text_28;
      d.align = LV_TEXT_ALIGN_CENTER;
      d.color = lv_color_hex(0xe8eaed);
      d.opa = 230;
      d.text = date.c_str();
      lv_area_t a1 = {0, 8, SCREEN_W - 1, 46};
      lv_draw_label(&layer, &d, &a1);
      if (val.length()) {
        d.color = lv_color_hex(accent);
        d.opa = LV_OPA_COVER;
        d.text = val.c_str();
        lv_area_t a2 = {0, 56, SCREEN_W - 1, 94};
        lv_draw_label(&layer, &d, &a2);
      }
      lv_canvas_finish_layer(clkCanvas, &layer);
    }
    clkDate = date;
    clkVal = val;
    changed = true;
  }
  if (changed) {
    const MxGrid &g = *run.m.grid;
    for (int r = 0; r < g.rows; r++)
      for (int c = 0; c < g.cols; c++)
        cells->kind[r * g.cols + c] = clkMask ? mx_clock_kind(g, c, r, clkMask, clkOvl, OV_Y, OV_H) : 0;
    frame.reset();   // alle Zellen neu zeichnen
  }
}

static void drawLoop() {
  if (!run.on) return;
  uint32_t now = millis();
  if (now - lastFrame < FRAME_MS) return;
  lastFrame = now;
  if (lv_screen_active() != scr) {   // jemand hat einen anderen Bildschirm geladen
    endRun("Bildschirm gewechselt");
    return;
  }
  uint32_t us0 = micros();
  clockUpdate();
  int64_t t = runNow() - run.t0;
  int gain = 256, glow = 0;
  if (run.beatAt && now - run.beatAt < 1500) gain = 150 + run.beatLvl * 106 / 255;   // Pegel -> Helligkeit
  if (run.peakAt && now - run.peakAt < 250) glow = 85 * (250 - (now - run.peakAt)) / 250;   // Taktschlag -> Leuchten
  if (run.fadeStart) {
    uint32_t e = now - run.fadeStart;
    if (e >= run.fadeMs) {
      endRun("Stopp");
      return;
    }
    gain = gain * (run.fadeMs - e) / run.fadeMs;
  }
  const MxGrid &g = *run.m.grid;
  for (int r = 0; r < g.rows; r++) {
    dirtyMin[r] = g.cols;
    dirtyMax[r] = -1;
  }
  memset(cells->dirty, 0, g.cols * g.rows);
  int vis = mx_render(run.m, t, gain, glow, frame, [](int c, int r, int gl, int cr, int cg, int cb, int bright, bool head) {
    int i = r * run.m.grid->cols + c;
    cells->glyph[i] = gl < 0 ? 255 : gl;
    cells->color[i] = (cr << 16) | (cg << 8) | cb;
    cells->bright[i] = bright;
    cells->head[i] = head;
    cells->dirty[i] = 1;
    if (c < dirtyMin[r]) dirtyMin[r] = c;
    if (c > dirtyMax[r]) dirtyMax[r] = c;
  });
  flushRows();
  statUs += micros() - us0;
  statFrames++;
  if (now - statT0 >= 2000) {
    statFps = statFrames * 1000.0f / (now - statT0);
    statMs = statFrames ? statUs / 1000.0f / statFrames : 0;
    statT0 = now;
    statFrames = statUs = 0;
  }
  if (run.m.dur && t > (int64_t)run.m.dur * 1000 && vis == 0) {
    if (run.saver) {
      // Schoner läuft weiter: neuer Durchlauf (kommt nur vor, wenn dur gesetzt war)
      run.t0 = runNow();
      frame.reset();
    } else {
      endRun("Dauer abgelaufen");
    }
  }
}

void onFlush(int x1, int y1, int x2, int y2) {
  if (!run.on || !cells) return;
  const MxGrid &g = *run.m.grid;
  int c1 = max(0, x1 / g.cw), c2 = min(g.cols - 1, x2 / g.cw);
  int r1 = max(0, y1 / g.ch), r2 = min(g.rows - 1, y2 / g.ch);
  for (int r = r1; r <= r2; r++)
    for (int c = c1; c <= c2; c++) frame.key[r * g.cols + c] = 0xffffffff;
}

void loop() {
  netLoop();
  drawLoop();
}

// ---------------- Bedienung ----------------
Params defaults() {
  Params p;
  p.dur = settings.mxDur;
  p.spd = settings.mxSpeed;
  p.dens = settings.mxDensity;
  p.col = settings.mxColor;
  p.txt = settings.mxText;
  return p;
}

static void startWith(const Params &p, bool send, bool saver, bool clock = false) {
  Snap::release();
  char id[9];
  randomId(id);
  uint32_t seed = esp_random();
  bool epoch = timeValid();
  int64_t t0 = (epoch ? epochMs() : (int64_t)millis()) + 500;
  if (send) {
    JsonDocument d;
    baseFields(d, "start");
    d["id"] = id;
    d["t0"] = t0;
    d["dur"] = p.dur;
    d["seed"] = seed;
    d["spd"] = p.spd;
    d["dens"] = p.dens;
    d["col"] = p.col;
    d["txt"] = p.txt;
    d["grp"] = "*";
    d["src"] = settings.effectiveHostname();
    sendRepeated(d);
    wasSeen(String("s") + id);   // eigenes Paket nicht noch einmal ausführen
  }
  beginRun(id, t0, epoch, p, send ? String("Panel") : String("Panel (lokal)"), saver, clock);
  run.m.seed = seed;
}

void startAll(const Params &p) { startWith(p, true, false); }
void startLocal(const Params &p) { startWith(p, false, false); }

void stopAll(uint16_t fadeMs) {
  JsonDocument d;
  baseFields(d, "stop");
  d["id"] = run.on ? run.id : "*";
  d["fade"] = fadeMs;
  sendRepeated(d);
  wasSeen(String("x") + (run.on ? run.id : "*"));
  beginFade(fadeMs);
}

void stopLocal(uint16_t fadeMs) { beginFade(fadeMs); }

void saverStart(bool forAll, bool clock) {
  if (run.on) return;
  Params p = defaults();
  p.dur = 0;   // läuft, bis jemand das Panel berührt
  startWith(p, forAll, true, clock);   // die anderen bekommen normalen Regen, die Uhr gibt es nur hier
  run.saverAll = forAll;
}

void saverEnd() {
  if (!run.on || !run.saver) return;
  if (run.saverAll) {
    JsonDocument d;
    baseFields(d, "stop");
    d["id"] = run.id;
    d["fade"] = 1000;
    sendRepeated(d);
    wasSeen(String("x") + run.id);
  }
  endRun("Bildschirmschoner beendet");
}

bool saverRunning() { return run.on && run.saver; }
bool running() { return run.on; }

void statusJson(JsonObject o) {
  o["udp"] = udpOpen;
  o["running"] = run.on;
  if (run.on) {
    o["id"] = run.id;
    o["src"] = run.src;
    o["saver"] = run.saver;
    o["dur"] = run.m.dur;
    o["t"] = (long)((runNow() - run.t0) / 1000);
    o["synced"] = run.epoch;
    o["fps"] = roundf(statFps * 10) / 10;
    o["ms"] = roundf(statMs * 10) / 10;
    o["clock"] = run.clock;
    o["size"] = String(run.m.grid->cw) + "x" + String(run.m.grid->ch);
  }
  o["timeValid"] = timeValid();
  JsonArray a = o["peers"].to<JsonArray>();
  uint32_t now = millis();
  for (auto &p : peers) {
    JsonObject e = a.add<JsonObject>();
    e["src"] = p.src;
    e["kind"] = p.kind;
    e["grp"] = p.grp;
    e["ver"] = p.ver;
    e["ip"] = p.ip;
    e["age"] = (now - p.last) / 1000;
  }
}

}  // namespace Matrix
