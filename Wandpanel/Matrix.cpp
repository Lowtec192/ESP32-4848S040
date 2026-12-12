// Matrix-Regen: Netz (UDP-Multicast/Broadcast) und Anzeige.
// Gezeichnet wird zellenweise direkt in den Bildspeicher des Displays (an LVGL vorbei);
// LVGL zeigt dabei nur einen schwarzen Bildschirm. Übermalt LVGL etwas, meldet flushCb
// den Bereich (onFlush), die Zellen dort werden im nächsten Bild neu gezeichnet.
#include "Matrix.h"
#include "MatrixCore.h"
#include "config.h"
#include "Settings.h"
#include "Board.h"
#include "Gui.h"
#include "Sd.h"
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
};
static Run run;
static MxFrame frame;
static lv_obj_t *scr = nullptr, *prevScr = nullptr;
static uint32_t lastFrame = 0;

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
    lv_obj_delete(scr);
    scr = nullptr;
  }
  if (!wasSaver) Gui::wake();   // danach normal weiter, nicht sofort Bildschirmschoner
}

static uint32_t colorOf(const String &c) {
  if (c.length() == 7 && c[0] == '#') return strtoul(c.c_str() + 1, nullptr, 16);
  return 0x00ff41;
}

// Durchlauf beginnen (eigener oder empfangener Start)
static void beginRun(const char *id, int64_t t0, bool epoch, const Params &p, const String &src, bool saver) {
  if (run.on && !run.saver && saver) return;   // läuft schon ein „echter“ Durchlauf: Schoner nicht dazwischen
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
  mx_set_text(run.m, p.txt.c_str());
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
// pro Zeile wird der geänderte Bereich am Stück ausgegeben (ein Zugriff statt vieler kleiner)
static int16_t cellGlyph[MX_W * MX_H];
static uint32_t cellColor[MX_W * MX_H];
static int8_t dirtyMin[MX_H], dirtyMax[MX_H];
static uint16_t *rowBuf = nullptr;   // 480 x 20 Pixel, im PSRAM

static void flushRows() {
  if (!rowBuf) rowBuf = (uint16_t *)heap_caps_malloc(SCREEN_W * MX_CH * 2, MALLOC_CAP_SPIRAM);
  if (!rowBuf) return;
  for (int r = 0; r < MX_H; r++) {
    if (dirtyMax[r] < dirtyMin[r]) continue;
    int c1 = dirtyMin[r], c2 = dirtyMax[r], w = (c2 - c1 + 1) * MX_CW;
    for (int c = c1; c <= c2; c++) {
      uint32_t col = cellColor[r * MX_W + c];
      mx_draw_cell(rowBuf + (c - c1) * MX_CW, w, cellGlyph[r * MX_W + c], col >> 16, (col >> 8) & 0xff, col & 0xff);
    }
    Board::gfx->draw16bitRGBBitmap(c1 * MX_CW, r * MX_CH, rowBuf, w, MX_CH);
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
  for (int r = 0; r < MX_H; r++) {
    dirtyMin[r] = MX_W;
    dirtyMax[r] = -1;
  }
  int vis = mx_render(run.m, t, gain, glow, frame, [](int c, int r, int g, int cr, int cg, int cb) {
    cellGlyph[r * MX_W + c] = g;
    cellColor[r * MX_W + c] = (cr << 16) | (cg << 8) | cb;
    if (c < dirtyMin[r]) dirtyMin[r] = c;
    if (c > dirtyMax[r]) dirtyMax[r] = c;
  });
  flushRows();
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
  if (!run.on) return;
  int c1 = max(0, x1 / MX_CW), c2 = min(MX_W - 1, x2 / MX_CW);
  int r1 = max(0, y1 / MX_CH), r2 = min(MX_H - 1, y2 / MX_CH);
  for (int r = r1; r <= r2; r++)
    for (int c = c1; c <= c2; c++) frame.key[r * MX_W + c] = 0xffffffff;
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

static void startWith(const Params &p, bool send, bool saver) {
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
  beginRun(id, t0, epoch, p, send ? String("Panel") : String("Panel (lokal)"), saver);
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

void saverStart(bool forAll) {
  if (run.on) return;
  Params p = defaults();
  p.dur = 0;   // läuft, bis jemand das Panel berührt
  startWith(p, forAll, true);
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
