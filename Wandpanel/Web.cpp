#include "Web.h"
#include "Picsum.h"
#include "config.h"
#include "Settings.h"
#include "Layout.h"
#include "Values.h"
#include "Snap.h"
#include "Gui.h"
#include "Net.h"
#include "Link.h"
#include "Board.h"
#include "WebAssets.h"
#include "Ota.h"
#include "Sd.h"
#include "Backup.h"
#include "Store.h"
#include "Slides.h"
#include <esp_heap_caps.h>
#include "Matrix.h"
#include "Boot.h"
#include "AlarmPins.h"
#include <SD.h>
#include <vector>
#include <WebServer.h>
#include <WiFi.h>
#include <Update.h>
#include <ArduinoJson.h>
#include <FFat.h>
#include <uri/UriBraces.h>

namespace Web {

static WebServer server(HTTP_PORT);
static bool restartPending = false, reconnectPending = false;
static uint32_t pendingAt = 0;
static String updateError;

static bool authOk() {
  return !settings.webPass.length() || (settings.apiKey.length() && server.header("X-API-Key") == settings.apiKey) ||
         server.authenticate(settings.webUser.c_str(), settings.webPass.c_str());
}

static bool auth() {
  if (authOk()) return true;
  server.requestAuthentication(BASIC_AUTH, FW_NAME);
  return false;
}

static void sendJson(JsonDocument &d, int code = 200) {
  String s;
  serializeJson(d, s);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", s);
}

static void sendOk() { server.send(200, "application/json", "{\"ok\":true}"); }

static void sendErr(const String &msg, int code = 400) {
  JsonDocument d;
  d["ok"] = false;
  d["error"] = msg;
  sendJson(d, code);
}

static bool bodyJson(JsonDocument &d) {
  if (deserializeJson(d, server.arg("plain"))) {
    sendErr("ungültiges JSON");
    return false;
  }
  return true;
}

static void serveAsset(const WebAsset &a) {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, a.mime, (const char *)a.data, a.len);
}

// ---------------- API ----------------
static void apiStatus() {
  if (!auth()) return;
  JsonDocument d;
  d["device"] = DEVICE_TYPE;
  d["name"] = settings.name;
  d["version"] = FW_VERSION;
#ifdef WANDPANEL_PIO_BUILD
  d["build"] = "pioarduino";
#else
  d["build"] = "Arduino IDE";
#endif
  d["board"] = BOARD_ID;
  d["boardName"] = BOARD_NAME;
  d["w"] = SCREEN_W;
  d["h"] = SCREEN_H;
  d["colsMax"] = GRID_COLS_MAX;
  d["hasRelays"] = (bool)HAS_RELAYS;
  d["hasBuzzer"] = (bool)HAS_BUZZER;
  d["fwFile"] = FW_FILE;
  d["bounceMax"] = BOUNCE_MAX;
  d["blFreqMax"] = BL_FREQ_MAX;
  d["serial"] = chipSuffix();
  d["hostname"] = settings.effectiveHostname();
  d["ip"] = Net::ip();
  d["ssid"] = WiFi.SSID();
  d["rssi"] = Net::rssi();
  d["mac"] = WiFi.macAddress();
  d["ap"] = Net::apActive();
  d["uptime"] = millis() / 1000;
  d["heapFree"] = ESP.getFreeHeap();
  d["heapMin"] = ESP.getMinFreeHeap();
  d["swipeMs"] = Gui::swipeFrameMs();
  d["swipeFast"] = Gui::swipeFast();
  d["swipePics"] = Snap::count();
  d["heapSize"] = ESP.getHeapSize();
  d["psramFree"] = ESP.getFreePsram();
  d["psramSize"] = ESP.getPsramSize();
  d["temp"] = temperatureRead();
  d["fsUsed"] = Layout::fsUsed();
  d["fsTotal"] = Layout::fsTotal();
  d["sketchSize"] = ESP.getSketchSize();
  d["sketchFree"] = ESP.getFreeSketchSpace();
  d["page"] = Gui::page();
  d["pages"] = Gui::pageCount();
  d["sleep"] = Gui::sleepLevel();
  d["brightness"] = Board::backlight();
  d["touch"] = Board::touchOk();
  d["adapter"] = Link::adapterConnected();
  d["clients"] = Link::clientCount();
  d["values"] = Values::count();
  d["layoutRev"] = Layout::revision();
  d["time"] = (uint32_t)time(nullptr);
  Ota::toJson(d["ota"].to<JsonObject>());
  Sd::toJson(d["sd"].to<JsonObject>());
  Store::toJson(d["store"].to<JsonObject>());
  if (settings.relays) {
    JsonArray r = d["relays"].to<JsonArray>();
    for (int i = 0; i < RELAY_COUNT; i++) r.add(Board::relayGet(i));
  }
  sendJson(d);
}

static void apiSettingsGet() {
  if (!auth()) return;
  JsonDocument d;
  settings.toJson(d.to<JsonObject>());
  sendJson(d);
}

static void apiSettingsPost() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  uint8_t oldRot = settings.rotation;
  bool oldRelays = settings.relays;
  bool net = settings.fromJson(d.as<JsonObjectConst>());
  settings.save();
  if (d["alarmPin"].is<const char *>()) AlarmPins::resetFails("=");   // neue PIN hebt die Sperre auf
  Picsum::settingsChanged();
  Board::panelResync();
  Events::add("Einstellungen geändert (Web)");
  Backup::scheduleAuto();
  if (settings.displayRestartNeeded) { restartPending = true; pendingAt = millis(); }
  if (settings.rotation != oldRot) Gui::applyRotation();
  if (settings.relays != oldRelays) Board::relaysBegin();
  Board::buzzerBegin();
  Board::backlightBegin();
  Gui::wake();
  Gui::rebuild();   // Dezimalkomma usw. sofort anwenden
  if (net) {
    reconnectPending = true;
    pendingAt = millis();
  }
  JsonDocument r;
  r["ok"] = true;
  r["reconnect"] = net;
  r["restart"] = settings.displayRestartNeeded;
  sendJson(r);
}

static void apiSchedGet() {   // nächste Schaltzeiten (vom Adapter gemeldet)
  if (!auth()) return;
  JsonDocument d;
  Gui::schedJson(d.to<JsonObject>());
  sendJson(d);
}

static void apiLayoutGet() {
  if (!auth()) return;
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", Layout::json());
}

static void apiLayoutPost() {
  if (!auth()) return;
  String err;
  bool ok = Layout::set(server.arg("plain"), err);
  Board::panelResync();
  if (!ok) return sendErr(err);
  AlarmPins::prune();
  Gui::rebuild();
  Gui::wake();
  Link::sendIds();
  Events::add("Seiten-Layout gespeichert (Web)");
  Backup::scheduleAuto();
  JsonDocument r;
  r["ok"] = true;
  r["rev"] = Layout::revision();
  sendJson(r);
}

static void apiLayoutReset() {
  if (!auth()) return;
  Layout::resetToDefault();
  String err;
  Layout::set(Layout::json(), err);
  Board::panelResync();
  Gui::rebuild();
  Link::sendIds();
  sendOk();
}

// {"id":"wert", ...} – Werte setzen, als kämen sie aus ioBroker
static void apiValues() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  for (JsonPair kv : d.as<JsonObject>()) Values::set(kv.key().c_str(), kv.value().as<String>());
  sendOk();
}

static void apiValuesGet() {
  if (!auth()) return;
  JsonDocument d;
  for (auto &kv : Values::all()) d[kv.first] = kv.second;
  sendJson(d);
}

static void apiPage() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  Gui::showPage(d["page"] | 0);
  Gui::wake();
  sendOk();
}

static void apiDisplay() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  if (d["wake"] | false) Gui::wake();
  if (d["toast"].is<const char *>()) { Gui::wake(); Gui::toast(d["toast"].as<const char *>(), d["ms"] | 3000); }
  // Kalibrierung der Beleuchtung: Rohwert (Tastgrad in %) und Frequenz für ca. 5 s
  if (d["blTest"].is<float>()) Board::backlightTest(d["blTest"].as<float>(), d["blFreq"] | 0);
  if (d["brightness"].is<int>()) {
    settings.brightness = constrain(d["brightness"].as<int>(), 5, 100);
    settings.save();
    Board::panelResync();
    Gui::wake();
  }
  sendOk();
}

static void apiRelay() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  int n = d["relay"] | 0;
  if (!settings.relays || n < 1 || n > RELAY_COUNT) return sendErr("Relais nicht verfügbar");
  bool on = d["on"] | false;
  Board::relaySet(n - 1, on);
  Values::set("relay:" + String(n), on ? "true" : "false");
  sendOk();
}

static void apiScreen() {
  if (!auth()) return;
  WiFiClient c = server.client();
  c.setNoDelay(false);
  server.setContentLength(Board::screenshotSize());
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "image/bmp", "");
  Board::screenshotWrite(c);
}

// Live-Ansicht: nur geänderte 32x32-Blöcke senden (die Auflösung muss durch 32 teilbar sein). Je Ansicht (sid) merkt sich das Panel die Prüfsummen
// der zuletzt gesendeten Blöcke (2 Ansichten gleichzeitig). Antwort binär:
// "WPD1", u16 Breite, u16 Höhe, u8 Blockgröße, u16 Anzahl, je Block: u8 bx, u8 by, blk*blk RGB565 (LE)
static const int LV_BLK = 32, LV_NX = SCREEN_W / LV_BLK, LV_NY = SCREEN_H / LV_BLK;
struct LiveView { uint32_t sid = 0, used = 0; uint32_t hash[LV_NX * LV_NY]; };
static LiveView liveViews[2];

static uint32_t blkHash(const uint16_t *p, int n) {
  const uint32_t *w = (const uint32_t *)p;
  uint32_t h = 2166136261u;
  for (int i = 0; i < n / 2; i++) h = (h ^ w[i]) * 16777619u;
  return h;
}

static void apiScreenDiff() {
  if (!auth()) return;
  uint32_t sid = strtoul(server.arg("s").c_str(), nullptr, 10);
  bool full = server.hasArg("full");
  LiveView *v = nullptr;
  for (auto &l : liveViews)
    if (l.sid == sid && sid) v = &l;
  if (!v) {   // neue Ansicht: ältesten Platz nehmen, alles senden
    v = liveViews[0].used <= liveViews[1].used ? &liveViews[0] : &liveViews[1];
    v->sid = sid;
    full = true;
  }
  v->used = millis();
  // erst nur Prüfsummen bilden, dann die geänderten Blöcke einzeln lesen und senden: so reicht ein Block als Puffer.
  // Ändert sich einer dazwischen, passt die Prüfsumme nicht mehr und er kommt beim nächsten Abruf noch einmal.
  static uint16_t *buf = nullptr;
  if (!buf) buf = (uint16_t *)heap_caps_malloc(LV_BLK * LV_BLK * 2, MALLOC_CAP_SPIRAM);
  if (!buf) return sendErr("kein Speicher");
  uint8_t list[LV_NX * LV_NY][2];
  int n = 0;
  for (int by = 0; by < LV_NY; by++)
    for (int bx = 0; bx < LV_NX; bx++) {
      Board::screenBlock(bx, by, LV_BLK, buf);
      uint32_t h = blkHash(buf, LV_BLK * LV_BLK);
      int i = by * LV_NX + bx;
      if (!full && v->hash[i] == h) continue;
      v->hash[i] = h;
      list[n][0] = bx;
      list[n][1] = by;
      n++;
    }
  size_t blkBytes = LV_BLK * LV_BLK * 2;
  WiFiClient c = server.client();
  c.setNoDelay(false);
  server.setContentLength(11 + (size_t)n * (2 + blkBytes));
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/octet-stream", "");
  uint8_t hdr[11] = {'W', 'P', 'D', '1', (uint8_t)(SCREEN_W & 255), (uint8_t)(SCREEN_W >> 8), (uint8_t)(SCREEN_H & 255),
                     (uint8_t)(SCREEN_H >> 8), (uint8_t)LV_BLK, (uint8_t)(n & 255), (uint8_t)(n >> 8)};
  c.write(hdr, sizeof(hdr));
  for (int k = 0; k < n; k++) {
    c.write(list[k], 2);
    Board::screenBlock(list[k][0], list[k][1], LV_BLK, buf);
    c.write((const uint8_t *)buf, blkBytes);
  }
}

static void apiScan() {
  if (!auth()) return;
  int n = WiFi.scanNetworks(false, false);
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  for (int i = 0; i < n; i++) {
    bool dup = false;
    for (JsonObject o : a)
      if (o["ssid"] == WiFi.SSID(i)) dup = true;
    if (dup || !WiFi.SSID(i).length()) continue;
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = WiFi.SSID(i);
    o["rssi"] = WiFi.RSSI(i);
    o["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  sendJson(d);
}

static void apiToken() {
  if (!auth()) return;
  JsonDocument d;
  d["token"] = Link::uiToken();
  d["port"] = WS_PORT;
  sendJson(d);
}

static void apiRestart() {
  if (!auth()) return;
  sendOk();
  restartPending = true;
  pendingAt = millis();
}

// ---------------- Hintergrundbild und eigene Icons ----------------
// Hochladen als multipart (Feld "file"); die Daten sind schon im Zielformat (Browser rechnet um)
static File upFile;
static String upError;
static size_t upExpect = 0, upGot = 0;

// expect = 0: Größe frei, dann muss valid() die fertige Datei gutheißen
static void rawUpload(const String &path, size_t expect, bool (*valid)(const String &) = nullptr) {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    upError = "";
    upGot = 0;
    upExpect = expect;
    if (!auth()) { upError = "Anmeldung"; return; }
    Sd::mkdirs(FFat, path.substring(0, path.lastIndexOf('/')));
    upFile = FFat.open(path + ".tmp", FILE_WRITE);
    if (!upFile) upError = "Datei kann nicht angelegt werden";
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (upFile && upFile.write(up.buf, up.currentSize) != up.currentSize) upError = "Schreiben fehlgeschlagen";
    upGot += up.currentSize;
  } else if (up.status == UPLOAD_FILE_END) {
    if (upFile) upFile.close();
    if (!upError.length() && valid && !valid(path + ".tmp")) upError = "kein gültiges Bild";
    if (!upError.length() && upExpect && upGot != upExpect) upError = "falsche Größe (" + String(upGot) + " statt " + String(upExpect) + " Bytes)";
    if (upError.length()) FFat.remove(path + ".tmp");
    else { FFat.remove(path); FFat.rename(path + ".tmp", path); }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
    FFat.remove(path + ".tmp");
    upError = "abgebrochen";
  }
}

static void uploadDone() {
  Board::panelResync();
  if (!auth()) return;
  if (upError.length()) return sendErr(upError);
  Gui::reloadAssets();
  Backup::scheduleAuto();
  sendOk();
}

static void sendFile(const char *path) {
  if (!auth()) return;
  File f = FFat.open(path);
  if (!f) return sendErr("nicht vorhanden", 404);
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(f, "application/octet-stream");
  f.close();
}

static bool validIconName(const String &n) {
  if (!n.length() || n.length() > 24) return false;
  for (char ch : n)
    if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_') return false;
  return true;
}

static void apiIconList() {
  if (!auth()) return;
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  File dir = FFat.open(ICON_DIR);
  if (dir && dir.isDirectory())
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      String n = f.name();
      if (n.endsWith(".a8")) a.add(n.substring(0, n.length() - 3));
    }
  sendJson(d);
}

// ---------------- Hintergrund von picsum.photos (lädt das Panel) ----------------
static void apiPicsumGet() {
  if (!auth()) return;
  JsonDocument d;
  Picsum::statusJson(d.to<JsonObject>());
  sendJson(d);
}

static void apiPicsumPost() {   // {"next":true} neues Bild, {"save":true} auf die SD-Karte (Diashow-Ordner)
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  JsonDocument r;
  if (d["next"] | false) {
    if (!settings.pxOn) return sendErr("picsum.photos ist ausgeschaltet");
    Picsum::next();
    Events::add("picsum: neues Bild angefordert");
  }
  if (d["save"] | false) {
    String file, err;
    if (!Picsum::saveToSd(file, err)) return sendErr(err);
    r["file"] = file;
    Events::add("picsum: Bild gespeichert (%s)", file.c_str());
  }
  r["ok"] = true;
  sendJson(r);
}

static void apiPicsumImg() {   // aktuelles Bild als RGB565 (wie /api/bg), für die Vorschau im Designer
  if (!auth()) return;
  const lv_image_dsc_t *img = Picsum::image();
  if (!img) return sendErr("kein Bild", 404);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(img->data_size);
  server.send(200, "application/octet-stream", "");
  server.client().write(img->data, img->data_size);
}

static void apiPicsumJpg() {   // Originalbild
  if (!auth()) return;
  const uint8_t *p;
  size_t n;
  if (!Picsum::currentJpeg(p, n)) return sendErr("kein Bild", 404);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(n);
  server.send(200, "image/jpeg", "");
  server.client().write(p, n);
}

// ---------------- weitere Hintergrundbilder (je Seite) ----------------
static void apiBgList() {
  if (!auth()) return;
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  File dir = FFat.open(BG_DIR);
  if (dir && dir.isDirectory())
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      String n = f.name();
      n = n.substring(n.lastIndexOf('/') + 1);
      if (n.endsWith(".rgb565")) a.add(n.substring(0, n.length() - 7));
    }
  sendJson(d);
}

// ---------------- Dateibrowser (SD-Karte und interner Speicher) ----------------
static fs::FS *pickFs(const String &n) {
  if (n == "int") return &FFat;
  if (n == "sd" && Sd::mounted()) return &SD;
  return nullptr;
}

static bool safePath(const String &p) {
  return p.startsWith("/") && p.length() < 200 && p.indexOf("..") < 0 && p.indexOf("//") < 0 &&
         p.indexOf('\\') < 0;
}

static String baseName(const String &p) { return p.substring(p.lastIndexOf('/') + 1); }

static void apiFiles() {
  if (!auth()) return;
  String fsn = server.arg("fs"), path = server.hasArg("path") ? server.arg("path") : String("/");
  if (fsn == "sd" && !Sd::mounted()) Sd::remount();
  fs::FS *f = pickFs(fsn);
  if (!f) return sendErr(fsn == "sd" ? "keine SD-Karte erkannt" : "unbekannter Speicher", 404);
  if (!safePath(path)) return sendErr("ungültiger Pfad");
  File dir = f->open(path);
  if (!dir) {
    if (fsn == "sd") Sd::lost();
    return sendErr("Ordner nicht gefunden", 404);
  }
  if (!dir.isDirectory()) return sendErr("kein Ordner");
  JsonDocument d;
  d["fs"] = fsn;
  d["path"] = path;
  if (fsn == "sd") { d["total"] = Sd::total(); d["used"] = Sd::used(); }
  else { d["total"] = FFat.totalBytes(); d["used"] = FFat.usedBytes(); }
  JsonArray a = d["entries"].to<JsonArray>();
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    JsonObject o = a.add<JsonObject>();
    o["name"] = baseName(e.name());
    o["dir"] = e.isDirectory();
    if (!e.isDirectory()) o["size"] = e.size();
    time_t t = e.getLastWrite();
    if (t > 1000000000) o["time"] = (long long)t;
    if (a.size() >= 500) { d["truncated"] = true; break; }
  }
  dir.close();
  sendJson(d);
}

static const char *mimeOf(const String &p) {
  String l = p;
  l.toLowerCase();
  if (l.endsWith(".jpg") || l.endsWith(".jpeg")) return "image/jpeg";
  if (l.endsWith(".png")) return "image/png";
  if (l.endsWith(".txt") || l.endsWith(".log") || l.endsWith(".sha256")) return "text/plain; charset=utf-8";
  if (l.endsWith(".json")) return "application/json";
  return "application/octet-stream";
}

static void apiFileGet() {
  if (!auth()) return;
  fs::FS *f = pickFs(server.arg("fs"));
  String path = server.arg("path");
  if (!f || !safePath(path)) return sendErr("ungültig");
  // WLAN-Passwort im Klartext: ohne Anmeldung käme sonst jeder im Netz heran
  if (f == &FFat && Backup::isWifiFile(path) && !settings.webPass.length())
    return sendErr("wifi.txt ist nur lesbar, wenn ein Web-Passwort gesetzt ist", 403);
  File e = f->open(path);
  if (!e || e.isDirectory()) return sendErr("nicht gefunden", 404);
  if (server.hasArg("dl")) server.sendHeader("Content-Disposition", "attachment; filename=\"" + baseName(path) + "\"");
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(e, mimeOf(path));
  e.close();
  if (f == &FFat) Board::panelResync();
}

static String fuPath, fuFs;
static void fileUpload() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    upError = "";
    upGot = 0;
    if (!auth()) { upError = "Anmeldung"; return; }
    fuFs = server.arg("fs");
    String dir = server.arg("path");
    String name = baseName(up.filename);
    fs::FS *f = pickFs(fuFs);
    if (!f) { upError = "Speicher nicht verfügbar"; return; }
    if (!name.length() || name.startsWith(".")) { upError = "ungültiger Dateiname"; return; }
    fuPath = (dir == "/" ? String("") : dir) + "/" + name;
    if (!safePath(dir) || !safePath(fuPath)) { upError = "ungültiger Pfad"; return; }
    Sd::mkdirs(*f, dir);
    upFile = f->open(fuPath + ".tmp", FILE_WRITE);
    if (!upFile) upError = "Datei kann nicht angelegt werden";
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (upFile && !upError.length() && upFile.write(up.buf, up.currentSize) != up.currentSize) upError = "Schreiben fehlgeschlagen (Speicher voll?)";
    upGot += up.currentSize;
  } else if (up.status == UPLOAD_FILE_END || up.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
    fs::FS *f = pickFs(fuFs);
    if (!f) return;
    if (up.status == UPLOAD_FILE_ABORTED) upError = "abgebrochen";
    if (upError.length()) f->remove(fuPath + ".tmp");
    else { f->remove(fuPath); f->rename(fuPath + ".tmp", fuPath); }
  }
}

static void fileUploadDone() {
  if (fuFs == "int") Board::panelResync();
  if (!auth()) return;
  if (upError.length()) return sendErr(upError);
  if (fuFs == "sd") Ota::sdScan();
  sendOk();
}

static void apiFileOp() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  String op = d["op"] | "", fsn = d["fs"] | "", path = d["path"] | "";
  fs::FS *f = pickFs(fsn);
  if (!f) return sendErr("Speicher nicht verfügbar");
  if (!safePath(path) || path == "/") return sendErr("ungültiger Pfad");
  bool ok = false;
  if (op == "delete") {
    ok = Sd::removeTree(*f, path);
  } else if (op == "mkdir") {
    ok = Sd::mkdirs(*f, path);
  } else if (op == "rename") {
    String to = d["to"] | "";
    if (!safePath(to)) return sendErr("ungültiger Zielname");
    if (f->exists(to)) return sendErr("Ziel existiert bereits");
    if (f == &FFat && Backup::isWifiFile(path) && !settings.webPass.length()) return sendErr("nur mit Web-Passwort möglich", 403);
    ok = f->rename(path, to);
  } else {
    return sendErr("unbekannte Aktion");
  }
  if (f == &FFat) {
    Board::panelResync();
    Gui::reloadAssets();   // Bilder oder Icons könnten betroffen sein
  } else {
    Ota::sdScan();
  }
  if (!ok) return sendErr("fehlgeschlagen");
  sendOk();
}

static void apiSdMount() {
  if (!auth()) return;
  JsonDocument d;
  d["ok"] = Sd::remount();
  Sd::toJson(d["sd"].to<JsonObject>());
  Ota::sdScan();
  sendJson(d);
}

// ---------------- Sicherung ----------------
static void apiBackupGet() {
  if (!auth()) return;
  JsonDocument d;
  d["sd"] = Sd::mounted();
  d["auto"] = settings.autoBackup;
  Backup::list(d["list"].to<JsonArray>());
  sendJson(d);
}

// Für die Sicherung im ioBroker-Adapter. Passwörter nur, wenn die Anfrage sich ausgewiesen hat
static void apiBackupManifest() {
  if (!auth()) return;
  bool known = (settings.apiKey.length() && server.header("X-API-Key") == settings.apiKey) ||
               (settings.webPass.length() && server.authenticate(settings.webUser.c_str(), settings.webPass.c_str()));
  JsonDocument d;
  Backup::manifest(d.to<JsonObject>(), known);
  Board::panelResync();
  sendJson(d);
}

// Nächstes Bild der Diashow vom ioBroker-Adapter (roher Inhalt im Anfragetext)
static uint8_t *slBuf = nullptr;
static size_t slLen = 0, slCap = 0;
static const size_t SLIDE_MAX = 1024 * 1024;

static void slideRaw() {
  HTTPRaw &raw = server.raw();
  if (raw.status == RAW_START) {
    if (slBuf) heap_caps_free(slBuf);
    slBuf = nullptr;
    slLen = 0;
    int len = server.clientContentLength();
    slCap = len > 0 && (size_t)len <= SLIDE_MAX ? (size_t)len : 0;
    if (!Slides::active()) slCap = 0;   // Schoner ist inzwischen aus
    if (slCap) slBuf = (uint8_t *)heap_caps_malloc(slCap, MALLOC_CAP_SPIRAM);
  } else if (raw.status == RAW_WRITE) {
    if (!slBuf || slLen + raw.currentSize > slCap) return;
    memcpy(slBuf + slLen, raw.buf, raw.currentSize);
    slLen += raw.currentSize;
  } else if (raw.status == RAW_ABORTED) {
    if (slBuf) heap_caps_free(slBuf);
    slBuf = nullptr;
  }
}

static void slideDone() {
  bool ok = auth();
  if (ok && slBuf && slLen == slCap && Slides::deliver(slBuf, slLen)) slBuf = nullptr;   // gehört jetzt der Diashow
  if (slBuf) heap_caps_free(slBuf);
  slBuf = nullptr;
  if (ok) sendOk();   // auch wenn das Bild nicht mehr gebraucht wird
}

// Bild für eine Bild-Kachel vom ioBroker-Adapter, siehe GuiImage.cpp. Bei Rohdaten wertet der Webserver die Parameter
// der Adresse nicht aus, deshalb stehen die Angaben in den ersten 64 Byte: "WPI1 <n> <w> <h> <cf> <tag>", mit
// Leerzeichen aufgefüllt
static const size_t TI_HEAD = 64;
static char tiHead[TI_HEAD + 1];
static struct { int n, w, h; char cf[8], tag[20]; } ti;
static uint8_t *tiBuf = nullptr;
static size_t tiGot = 0, tiCap = 0;   // Byte insgesamt empfangen, davon Bilddaten erwartet
static String tiErr;

static void tileImgStart() {
  tiHead[TI_HEAD] = 0;
  if (sscanf(tiHead, "WPI1 %d %d %d %7s %19s", &ti.n, &ti.w, &ti.h, ti.cf, ti.tag) != 5) { tiErr = "Kopf fehlt"; return; }
  tiErr = Gui::imageExpect(ti.n, tiCap);
  if (tiErr.length()) return;
  tiBuf = (uint8_t *)heap_caps_malloc(tiCap, MALLOC_CAP_SPIRAM);
  if (!tiBuf) tiErr = "zu wenig Speicher auf dem Panel";
}

static void tileImgRaw() {
  HTTPRaw &raw = server.raw();
  if (raw.status == RAW_START) {
    heap_caps_free(tiBuf);
    tiBuf = nullptr;
    tiGot = 0;
    size_t len = server.clientContentLength();
    tiCap = len > TI_HEAD && len < 4 * 1024 * 1024 ? len - TI_HEAD : 0;
    tiErr = authOk() ? "" : "Anmeldung nötig";
  } else if (raw.status == RAW_WRITE) {
    const uint8_t *p = raw.buf;
    size_t n = raw.currentSize;
    if (tiGot < TI_HEAD) {
      size_t k = min(n, TI_HEAD - tiGot);
      memcpy(tiHead + tiGot, p, k);
      tiGot += k;
      p += k;
      n -= k;
      if (tiGot == TI_HEAD && !tiErr.length()) tileImgStart();
    }
    if (n && tiBuf && tiGot - TI_HEAD + n <= tiCap) memcpy(tiBuf + (tiGot - TI_HEAD), p, n);
    tiGot += n;
  } else if (raw.status == RAW_ABORTED) {
    heap_caps_free(tiBuf);
    tiBuf = nullptr;
  }
}

static void tileImgDone() {
  if (!auth()) return;   // dann wurde auch nichts angenommen
  if (tiBuf && tiGot == TI_HEAD + tiCap) {
    if (!Gui::imageDeliver(ti.n, ti.w, ti.h, ti.cf, ti.tag, tiBuf, tiCap)) tiErr = "Bild passt nicht";
  } else {
    heap_caps_free(tiBuf);
    if (!tiErr.length()) tiErr = "Übertragung unvollständig";
  }
  tiBuf = nullptr;
  if (tiErr.length()) return sendErr(tiErr);
  sendOk();
}

static void apiBackupPost() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  String a = d["action"] | "", name = d["name"] | "", err;
  if (a == "create") {
    if (!Backup::create(name, err)) return sendErr(err);
    return sendOk();
  }
  if (a == "delete") {
    if (!Backup::remove(name)) return sendErr("Löschen fehlgeschlagen");
    return sendOk();
  }
  if (a == "restore") {
    Backup::Options o;
    o.settings = d["settings"] | true;
    o.wifi = d["wifi"] | true;
    o.identity = d["identity"] | true;
    o.files = d["files"] | true;
    Gui::progress("Sicherung wird zurückgespielt", 30);
    if (!Backup::restore(name, o, err)) { Gui::progress("", -1); return sendErr(err); }
    Gui::progress("Fertig – Neustart", 100);
    sendOk();
    restartPending = true;
    pendingAt = millis();
    return;
  }
  sendErr("unbekannte Aktion");
}

// ---------------- Update von der SD-Karte, Ereignisse ----------------
static void apiSdUpdateGet() {
  if (!auth()) return;
  JsonDocument d;
  d["sd"] = Sd::mounted();
  d["current"] = FW_VERSION;
  Ota::sdScan();
  Ota::sdList(d["files"].to<JsonArray>());
  sendJson(d);
}

static void apiSdUpdatePost() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  String path = d["path"] | "";
  if (!safePath(path) || !SD.exists(path)) return sendErr("Datei nicht gefunden");
  if (Ota::busy()) return sendErr("Update läuft bereits");
  Ota::requestSdInstall(path);
  sendOk();
}

// Touch-Diagnose: was der GT911 gerade meldet (Web-UI fragt das im Test mehrmals pro Sekunde ab)
static void apiTouch() {
  if (!auth()) return;
  const Board::TouchInfo &t = Board::touchInfo();
  JsonDocument d;
  d["n"] = t.n;
  d["large"] = t.large;
  d["maxSize"] = t.maxSize;
  JsonArray a = d["points"].to<JsonArray>();
  for (uint8_t i = 0; i < t.n && i < 5; i++) {
    JsonObject p = a.add<JsonObject>();
    p["x"] = t.x[i];
    p["y"] = t.y[i];
    p["s"] = t.size[i];
  }
  sendJson(d);
}

// ---------------- Matrix-Regen ----------------
static void apiMatrixGet() {
  if (!auth()) return;
  JsonDocument d;
  Matrix::statusJson(d.to<JsonObject>());
  sendJson(d);
}

static void apiMatrixPost() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  const char *cmd = d["cmd"] | "";
  bool all = strcmp(d["scope"] | "all", "local") != 0;
  if (!strcmp(cmd, "start")) {
    Matrix::Params p = Matrix::defaults();
    if (d["dur"].is<int>()) p.dur = constrain(d["dur"].as<int>(), 0, 36000);
    if (d["spd"].is<int>()) p.spd = constrain(d["spd"].as<int>(), 25, 400);
    if (d["dens"].is<int>()) p.dens = constrain(d["dens"].as<int>(), 1, 100);
    if (d["col"].is<const char *>()) p.col = d["col"].as<const char *>();
    if (d["txt"].is<const char *>()) p.txt = d["txt"].as<const char *>();
    if (d["save"] | false) {   // als Vorgabe für das Schnellmenü und den Bildschirmschoner merken
      JsonDocument s;
      s["mxDur"] = p.dur; s["mxSpeed"] = p.spd; s["mxDensity"] = p.dens; s["mxColor"] = p.col; s["mxText"] = p.txt;
      settings.fromJson(s.as<JsonObjectConst>());
      settings.save();
      p = Matrix::defaults();
    }
    if (all) Matrix::startAll(p);
    else Matrix::startLocal(p);
  } else if (!strcmp(cmd, "stop")) {
    if (all) Matrix::stopAll(d["fade"] | 1000);
    else Matrix::stopLocal(d["fade"] | 1000);
  } else {
    return sendErr("cmd: start oder stop");
  }
  sendOk();
}

static void apiEvents() {
  if (!auth()) return;
  JsonDocument d;
  Events::toJson(d.to<JsonArray>());
  sendJson(d);
}

// ---------------- Online-Update (GitHub) ----------------
static void apiGithubGet() {
  if (!auth()) return;
  JsonDocument d;
  Ota::toJson(d.to<JsonObject>());
  sendJson(d);
}

static void apiGithubPost() {
  if (!auth()) return;
  JsonDocument d;
  if (!bodyJson(d)) return;
  const char *a = d["action"] | "check";
  if (Ota::busy()) return sendErr("Update läuft bereits");
  if (!Net::connected() || Net::apActive()) return sendErr("Panel hat keine Internetverbindung");
  if (!strcmp(a, "install")) Ota::requestInstall(); else Ota::requestCheck();
  sendOk();
}

// ---------------- Firmware-Update ----------------
static void updateUpload() {
  HTTPUpload &up = server.upload();
  static size_t total = 0;
  static int lastPct = -1;
  static bool checked = false;
  if (up.status == UPLOAD_FILE_START) {
    if (!auth()) return;
    Ota::uploadStarted();
    updateError = "";
    total = server.header("X-File-Size").toInt();
    lastPct = -1;
    checked = false;
    Serial.printf("[ota] Start %s\n", up.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) updateError = Update.errorString();
    Gui::progress("Firmware-Update", 0);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (updateError.length()) return;
    if (!Update.progress() && !checked) {
      checked = true;
      updateError = Ota::imageMismatch(up.buf, up.currentSize);
      if (updateError.length()) { Update.abort(); return; }
    }
    if (Update.write(up.buf, up.currentSize) != up.currentSize) updateError = Update.errorString();
    if (total) {
      int pct = Update.progress() * 100 / total;
      if (pct != lastPct && pct % 5 == 0) { Board::panelResync(); Gui::progress("Firmware-Update", pct); lastPct = pct; }
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (!updateError.length() && !Update.end(true)) updateError = Update.errorString();
    Gui::progress(updateError.length() ? "Update fehlgeschlagen" : "Update fertig – Neustart", 100);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    updateError = "abgebrochen";
  }
}

static void updateDone() {
  if (!auth()) return;
  if (updateError.length() || Update.hasError()) {
    Gui::progress("", -1);
    return sendErr("Update fehlgeschlagen: " + updateError, 500);
  }
  sendOk();
  restartPending = true;
  pendingAt = millis();
}

// ---------------- Start ----------------
static void notFound() {
  // Captive Portal: fremde Hosts auf die Einrichtungsseite umleiten
  if (Net::apActive() && server.hostHeader() != WiFi.softAPIP().toString()) {
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
    return;
  }
  sendErr("nicht gefunden", 404);
}

void begin() {
  const char *hdrs[] = {"X-API-Key", "X-File-Size"};
  server.collectHeaders(hdrs, 2);
  for (size_t i = 0; i < WEB_ASSET_COUNT; i++) {
    const WebAsset *a = &WEB_ASSETS[i];
    server.on(a->path, HTTP_GET, [a]() {
      if (a->protect && !auth()) return;
      serveAsset(*a);
    });
  }
  server.on("/api/status", HTTP_GET, apiStatus);
  server.on("/api/settings", HTTP_GET, apiSettingsGet);
  server.on("/api/settings", HTTP_POST, apiSettingsPost);
  server.on("/api/layout", HTTP_GET, apiLayoutGet);
  server.on("/api/sched", HTTP_GET, apiSchedGet);
  server.on("/api/layout", HTTP_POST, apiLayoutPost);
  server.on("/api/layout/reset", HTTP_POST, apiLayoutReset);
  server.on("/api/values", HTTP_GET, apiValuesGet);
  server.on("/api/values", HTTP_POST, apiValues);
  server.on("/api/page", HTTP_POST, apiPage);
  server.on("/api/display", HTTP_POST, apiDisplay);
  server.on("/api/relay", HTTP_POST, apiRelay);
  server.on("/api/screen.bmp", HTTP_GET, apiScreen);
  server.on("/api/wifi/scan", HTTP_GET, apiScan);
  server.on("/api/wstoken", HTTP_GET, apiToken);
  server.on("/api/restart", HTTP_POST, apiRestart);
  server.on("/api/update", HTTP_POST, updateDone, updateUpload);
  server.on("/api/update/github", HTTP_GET, apiGithubGet);
  server.on("/api/bg", HTTP_GET, []() { sendFile(BG_FILE); });
  server.on("/api/bg", HTTP_POST, uploadDone, []() { rawUpload(BG_FILE, SCREEN_W * SCREEN_H * 2); });
  server.on("/api/bg/delete", HTTP_POST, []() {
    if (!auth()) return;
    FFat.remove(BG_FILE);
    Board::panelResync();
    Gui::reloadAssets();
    sendOk();
  });
  server.on("/api/alarm/pins", HTTP_GET, []() {   // nur die Kennungen, nie die PINs
    if (!auth()) return;
    JsonDocument d;
    AlarmPins::ids(d["ids"].to<JsonArray>());
    sendJson(d);
  });
  server.on("/api/alarm/pins", HTTP_POST, []() {  // {"Kennung":"1234"}; was das Layout nicht nutzt, fällt beim Speichern weg
    if (!auth()) return;
    JsonDocument d;
    if (!bodyJson(d)) return;
    String err;
    bool ok = AlarmPins::merge(d.as<JsonObjectConst>(), err);
    Board::panelResync();
    if (!ok) return sendErr(err);
    sendOk();
  });
  server.on("/api/boot/img", HTTP_GET, []() { sendFile(BOOT_IMG); });
  server.on("/api/boot/img", HTTP_POST, []() {
    Board::panelResync();
    if (!auth()) return;
    if (upError.length()) return sendErr(upError);
    Boot::remember();
    Backup::scheduleAuto();
    sendOk();
  }, []() { rawUpload(BOOT_IMG, 0, Boot::validImage); });
  server.on("/api/boot/img/delete", HTTP_POST, []() {
    if (!auth()) return;
    FFat.remove(BOOT_IMG);
    Boot::remember();
    Board::panelResync();
    sendOk();
  });
  server.on("/api/boot/test", HTTP_POST, []() {   // Startanimation einmal zeigen, Angaben wie layout.boot
    if (!auth()) return;
    JsonDocument d;
    if (!bodyJson(d)) return;
    if (!Boot::test(d.as<JsonObjectConst>())) return sendErr("gerade nicht möglich (läuft schon etwas oder ausgeschaltet)");
    sendOk();
  });
  server.on("/api/icons", HTTP_GET, apiIconList);
  server.on(UriBraces("/api/icons/{}"), HTTP_GET, []() {
    String n = server.pathArg(0);
    if (!validIconName(n)) return sendErr("Name ungültig");
    sendFile((String(ICON_DIR "/") + n + ".a8").c_str());
  });
  server.on(UriBraces("/api/icons/{}"), HTTP_POST, uploadDone, []() {
    String n = server.pathArg(0);
    if (!validIconName(n)) { upError = "Name ungültig (a-z, 0-9, - und _)"; return; }
    rawUpload(String(ICON_DIR "/") + n + ".a8", ICON_PX * ICON_PX);
  });
  server.on(UriBraces("/api/icons/{}/delete"), HTTP_POST, []() {
    if (!auth()) return;
    String n = server.pathArg(0);
    if (!validIconName(n)) return sendErr("Name ungültig");
    FFat.remove(String(ICON_DIR "/") + n + ".a8");
    Board::panelResync();
    Gui::reloadAssets();
    sendOk();
  });
  server.on("/api/update/github", HTTP_POST, apiGithubPost);
  server.on("/api/bgs", HTTP_GET, apiBgList);
  server.on(UriBraces("/api/bgs/{}"), HTTP_GET, []() {
    String n = server.pathArg(0);
    if (!validIconName(n)) return sendErr("Name ungültig");
    sendFile((String(BG_DIR "/") + n + ".rgb565").c_str());
  });
  server.on(UriBraces("/api/bgs/{}"), HTTP_POST, uploadDone, []() {
    String n = server.pathArg(0);
    if (!validIconName(n)) { upError = "Name ungültig (a-z, 0-9, - und _)"; return; }
    rawUpload(String(BG_DIR "/") + n + ".rgb565", SCREEN_W * SCREEN_H * 2);
  });
  server.on(UriBraces("/api/bgs/{}/delete"), HTTP_POST, []() {
    if (!auth()) return;
    String n = server.pathArg(0);
    if (!validIconName(n)) return sendErr("Name ungültig");
    FFat.remove(String(BG_DIR "/") + n + ".rgb565");
    Board::panelResync();
    Gui::reloadAssets();
    sendOk();
  });
  server.on("/api/files", HTTP_GET, apiFiles);
  server.on("/api/files/get", HTTP_GET, apiFileGet);
  server.on("/api/files/upload", HTTP_POST, fileUploadDone, fileUpload);
  server.on("/api/files/op", HTTP_POST, apiFileOp);
  server.on("/api/sd/mount", HTTP_POST, apiSdMount);
  server.on("/api/backup", HTTP_GET, apiBackupGet);
  server.on("/api/backup", HTTP_POST, apiBackupPost);
  server.on("/api/backup/manifest", HTTP_GET, apiBackupManifest);
  server.on("/api/slide", HTTP_POST, slideDone, slideRaw);
  server.on("/api/tileimg", HTTP_POST, tileImgDone, tileImgRaw);
  server.on("/api/update/sd", HTTP_GET, apiSdUpdateGet);
  server.on("/api/update/sd", HTTP_POST, apiSdUpdatePost);
  server.on("/api/events", HTTP_GET, apiEvents);
  server.on("/api/touch", HTTP_GET, apiTouch);
  server.on("/api/screen.diff", HTTP_GET, apiScreenDiff);
  server.on("/api/picsum", HTTP_GET, apiPicsumGet);
  server.on("/api/picsum", HTTP_POST, apiPicsumPost);
  server.on("/api/picsum/img", HTTP_GET, apiPicsumImg);
  server.on("/api/picsum.jpg", HTTP_GET, apiPicsumJpg);
  server.on("/api/matrix", HTTP_GET, apiMatrixGet);
  server.on("/api/matrix", HTTP_POST, apiMatrixPost);
  server.onNotFound(notFound);
  server.begin();
}

void loop() {
  server.handleClient();
  if (reconnectPending && millis() - pendingAt > 500) {
    reconnectPending = false;
    Net::reconnect();
  }
  if (restartPending && millis() - pendingAt > 800) {
    delay(200);
    ESP.restart();
  }
}

}  // namespace Web
