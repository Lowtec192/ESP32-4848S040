// Zufälliges Hintergrundbild von picsum.photos, vom Panel selbst geladen (siehe Picsum.h).
// Ablauf im Task (Kern 0, niedrige Priorität):
//   https://picsum.photos/<Breite>/<Höhe>.jpg  → 302 auf fastly.picsum.photos/id/<id>/<Breite>/<Höhe>.jpg?hmac=…
//   JPEG in den PSRAM laden, mit stb_image in den hinteren Puffer dekodieren (auch progressiv), abdunkeln,
//   im internen Speicher sichern und fertig melden. loop() tauscht dann nur die Puffer.
// Unschärfe und schwarz-weiß rechnet picsum; bei Änderung wird dasselbe Bild (gleiche ID) neu geholt.
#include "Picsum.h"
#include "config.h"
#include "Settings.h"
#include "Matrix.h"
#include "Sd.h"
#include "Gui.h"
#include <WiFi.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <FFat.h>
#include <SD.h>
#include <time.h>
#include <esp_heap_caps.h>

extern const uint8_t ca_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ca_bundle_end[] asm("_binary_x509_crt_bundle_end");

// StbJpeg.cpp
uint8_t *stbJpegDecode(const uint8_t *data, size_t len, int *w, int *h, const char **err);
void stbJpegFree(uint8_t *p);

namespace Picsum {

static const int PW = SCREEN_W, PH = SCREEN_H;   // ganzer Bildschirm
static const char *JPG_FILE = "/picsum.jpg";
static const char *META_FILE = "/picsum.json";
static const size_t JPG_MAX = 400 * 1024;
static const size_t NEED_FREE = 75 * 1024;   // interner RAM frei, bevor HTTPS startet

struct Meta {
  int id = -1;
  String author;
  uint32_t t = 0;      // geladen (Unix-Zeit, 0 = unbekannt)
  uint32_t ms = 0;     // geladen (millis)
};

static uint8_t *buf[2] = {nullptr, nullptr};
static lv_image_dsc_t dsc[2];
static uint8_t *jpgCur = nullptr, *jpgNew = nullptr;   // jpgCur gehört zum angezeigten Bild
static size_t jpgCurLen = 0, jpgNewLen = 0;
static Meta cur, nxt;
static volatile int front = -1;   // -1 = noch kein Bild
static volatile bool backReady = false, backSameJpg = false;
static volatile bool reqNext = false, reqRefetch = false, reqRedecode = false;
static volatile bool busy = false;
static String lastError;            // nur im Task benutzen; nach außen über publish()
// Task (Kern 0) und Web-Server (Kern 1) greifen gleichzeitig zu: Fehlertext und Ereignis nur unter Sperre
// als feste Puffer weitergeben – ein String, der gerade im anderen Kern neu belegt wird, bringt das Panel zum Absturz.
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static char errBuf[160] = "";
static char evBuf[96] = "";
static volatile uint8_t waitWhy = 0;   // 0 –, 1 Matrix läuft, 2 kein WLAN, 3 zu wenig RAM
static void publish() {
  portENTER_CRITICAL(&mux);
  strlcpy(errBuf, lastError.c_str(), sizeof(errBuf));
  portEXIT_CRITICAL(&mux);
}
static void event(const char *fmt, ...) {   // wird in loop() ins Ereignisprotokoll übernommen
  char m[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(m, sizeof(m), fmt, ap);
  va_end(ap);
  portENTER_CRITICAL(&mux);
  strlcpy(evBuf, m, sizeof(evBuf));
  portEXIT_CRITICAL(&mux);
}
static uint32_t lastTry = 0, lastDecodeMs = 0;
static TaskHandle_t task = nullptr;
static bool lastOn = false, lastGray = false;
static uint8_t lastBlur = 0, lastDark = 0;

static bool timeValid() { return time(nullptr) > 1700000000; }

// ---------------- Dekodieren ----------------
// stb_image (StbJpeg.cpp): auch progressive JPEGs. Mittiger Ausschnitt im Seitenverhältnis des Displays,
// beim Verkleinern Mittelwert über die Quellpixel, dabei abdunkeln und nach RGB565 wandeln.

static bool decode(const uint8_t *jpg, size_t len, uint8_t *out) {
  uint32_t t0 = millis();
  int W = 0, H = 0;
  const char *why = nullptr;
  uint8_t *rgb = ::stbJpegDecode(jpg, len, &W, &H, &why);
  if (!rgb) {
    lastError = String("Bild nicht lesbar (") + (why ? why : "unbekannt") + ")";
    return false;
  }
  uint32_t mul = (100 - constrain((int)settings.pxDark, 0, 80)) * 256 / 100;
  // größter mittiger Ausschnitt mit PW:PH
  int SW = W, SH = (int)((int64_t)W * PH / PW);
  if (SH > H) { SH = H; SW = (int)((int64_t)H * PW / PH); }
  int offX = (W - SW) / 2, offY = (H - SH) / 2;
  uint16_t *o = (uint16_t *)out;
  for (int y = 0; y < PH; y++) {
    int sy0 = offY + y * SH / PH, sy1 = max(sy0 + 1, offY + (y + 1) * SH / PH);
    for (int x = 0; x < PW; x++) {
      int sx0 = offX + x * SW / PW, sx1 = max(sx0 + 1, offX + (x + 1) * SW / PW);
      uint32_t r = 0, g = 0, b = 0, c = 0;
      for (int sy = sy0; sy < sy1; sy++) {
        const uint8_t *p = rgb + ((size_t)sy * W + sx0) * 3;
        for (int sx = sx0; sx < sx1; sx++, p += 3) { r += p[0]; g += p[1]; b += p[2]; c++; }
      }
      r = r * mul / (c << 8); g = g * mul / (c << 8); b = b * mul / (c << 8);
      o[(size_t)y * PW + x] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    }
    if ((y & 31) == 31) vTaskDelay(1);   // Kern 0 nicht ganz blockieren
  }
  ::stbJpegFree(rgb);
  lastDecodeMs = millis() - t0;
  return true;
}

// ---------------- Laden ----------------
static void secureClient(NetworkClientSecure &c) {
  c.setCACertBundle(ca_bundle_start, ca_bundle_end - ca_bundle_start);
  c.setHandshakeTimeout(20);
  c.setTimeout(15);
}

static int idFromUrl(const String &u) {
  int i = u.indexOf("/id/");
  return i < 0 ? -1 : u.substring(i + 4).toInt();
}

static String query() {
  String q;
  if (settings.pxGray) q += "grayscale";
  if (settings.pxBlur) q += String(q.length() ? "&" : "") + "blur=" + String(constrain((int)settings.pxBlur, 1, 10));
  return q.length() ? "?" + q : "";
}

// schreibt in einen festen Puffer (für HTTPClient::writeToStream)
class BufStream : public Stream {
 public:
  BufStream(uint8_t *b, size_t cap) : buf(b), cap(cap) {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *d, size_t n) override {
    if (len + n > cap) { overflow = true; n = cap - len; }
    memcpy(buf + len, d, n);
    len += n;
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  uint8_t *buf;
  size_t cap, len = 0;
  bool overflow = false;
};

// GET mit bis zu 3 Weiterleitungen (jede Verbindung frisch). Bei Erfolg liegt das JPEG in jpgNew.
static bool download(int id) {
  String url = id < 0 ? String("https://picsum.photos/") + PW + "/" + PH + ".jpg"
                      : String("https://picsum.photos/id/") + id + "/" + PW + "/" + PH + ".jpg";
  url += query();
  for (int hop = 0; hop < 4; hop++) {
    NetworkClientSecure client;
    secureClient(client);
    HTTPClient http;
    http.setUserAgent(FW_NAME "/" FW_VERSION);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setTimeout(15000);
    const char *hdrs[] = {"Location", "Picsum-ID"};
    http.collectHeaders(hdrs, 2);
    if (!http.begin(client, url)) { lastError = "Verbindung fehlgeschlagen"; return false; }
    int code = http.GET();
    if (code >= 300 && code < 400) {
      String loc = http.header("Location");
      http.end();
      if (!loc.length()) { lastError = "Weiterleitung ohne Ziel"; return false; }
      if (loc.startsWith("/")) loc = "https://picsum.photos" + loc;
      int i = idFromUrl(loc);
      if (i >= 0) nxt.id = i;
      url = loc;
      continue;
    }
    if (code != 200) {
      lastError = "picsum.photos: " + (code < 0 ? HTTPClient::errorToString(code) : "HTTP " + String(code));
      if (code < 0) {
        char e[100] = "";
        if (client.lastError(e, sizeof(e)) && e[0]) lastError += String(" (TLS: ") + e + ")";
      }
      http.end();
      return false;
    }
    String pid = http.header("Picsum-ID");
    if (pid.length()) nxt.id = pid.toInt();
    if (nxt.id < 0) nxt.id = idFromUrl(url);
    int total = http.getSize();
    if (total > (int)JPG_MAX) { lastError = "Bild zu groß"; http.end(); return false; }
    size_t cap = total > 0 ? (size_t)total : JPG_MAX;   // Puffer in passender Größe (picsum: meist 30–80 kB)
    if (jpgNew) { heap_caps_free(jpgNew); jpgNew = nullptr; jpgNewLen = 0; }
    jpgNew = (uint8_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!jpgNew) { lastError = "zu wenig Speicher"; http.end(); return false; }
    BufStream bs(jpgNew, cap);
    int n = http.writeToStream(&bs);   // kümmert sich auch um "chunked"
    http.end();
    if (bs.overflow) { lastError = "Bild zu groß"; return false; }
    if (n < 0) { lastError = "Download abgebrochen: " + HTTPClient::errorToString(n); return false; }
    size_t got = bs.len;
    if (got < 200) { lastError = "leere Antwort"; return false; }
    if (cap > got + 4096) {
      uint8_t *p = (uint8_t *)heap_caps_realloc(jpgNew, got, MALLOC_CAP_SPIRAM);
      if (p) jpgNew = p;
    }
    jpgNewLen = got;
    return true;
  }
  lastError = "zu viele Weiterleitungen";
  return false;
}

static void fetchAuthor() {
  nxt.author = "";
  if (nxt.id < 0) return;
  NetworkClientSecure client;
  secureClient(client);
  HTTPClient http;
  http.setUserAgent(FW_NAME "/" FW_VERSION);
  http.setTimeout(8000);
  if (!http.begin(client, String("https://picsum.photos/id/") + nxt.id + "/info")) return;
  if (http.GET() == 200) {
    JsonDocument d;
    if (!deserializeJson(d, http.getString())) nxt.author = d["author"] | "";
  }
  http.end();
}

// Dateizugriffe nur aus dem Hauptprogramm: der Task hat seinen Stack im PSRAM, und solange der Flash
// beschrieben oder gelesen wird, ist der PSRAM-Cache aus.
static void saveLocal() {   // angezeigtes Bild sichern (nach dem Tausch)
  File f = FFat.open(JPG_FILE, FILE_WRITE);
  if (f) { f.write(jpgCur, jpgCurLen); f.close(); }
  JsonDocument d;
  d["id"] = cur.id;
  d["author"] = cur.author;
  d["t"] = cur.t;
  d["blur"] = settings.pxBlur;
  d["gray"] = settings.pxGray;
  f = FFat.open(META_FILE, FILE_WRITE);
  if (f) { serializeJson(d, f); f.close(); }
}

static bool ensureBuffers() {
  size_t fb = (size_t)PW * PH * 2;
  for (int i = 0; i < 2; i++) {
    if (!buf[i]) buf[i] = (uint8_t *)heap_caps_malloc(fb, MALLOC_CAP_SPIRAM);
    if (!buf[i]) return false;
    memset(&dsc[i], 0, sizeof(lv_image_dsc_t));
    dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc[i].header.cf = LV_COLOR_FORMAT_RGB565;
    dsc[i].header.w = PW;
    dsc[i].header.h = PH;
    dsc[i].header.stride = PW * 2;
    dsc[i].data = buf[i];
    dsc[i].data_size = fb;
  }
  return true;
}

static uint8_t *backBuf() { return buf[front == 0 ? 1 : 0]; }

// gesichertes Bild nach dem Start: Datei liest loop() (Hauptprogramm), dekodiert wird im Task
static volatile bool localReady = false;   // jpgNew/nxt enthalten das gesicherte Bild
static bool localTried = false;
static volatile bool fromNet = false;      // fertiges Bild kam aus dem Netz -> nach dem Tausch sichern

static void readLocal() {
  localTried = true;
  File f = FFat.open(JPG_FILE);
  if (!f || f.size() < 200 || f.size() > JPG_MAX) { if (f) f.close(); return; }
  if (jpgNew) heap_caps_free(jpgNew);
  jpgNew = (uint8_t *)heap_caps_malloc(f.size(), MALLOC_CAP_SPIRAM);
  if (!jpgNew) { f.close(); return; }
  jpgNewLen = f.read(jpgNew, f.size());
  f.close();
  nxt = Meta();
  f = FFat.open(META_FILE);
  if (f) {
    JsonDocument d;
    if (!deserializeJson(d, f)) {
      nxt.id = d["id"] | -1;
      nxt.author = d["author"] | "";
      nxt.t = d["t"] | 0;
      // Unschärfe/schwarz-weiß inzwischen anders eingestellt: dasselbe Bild neu holen
      if ((d["blur"] | 0) != settings.pxBlur || (d["gray"] | false) != settings.pxGray) reqRefetch = true;
    }
    f.close();
  }
  nxt.ms = 0;
  localReady = true;
}

static void decodeLocal() {
  localReady = false;
  busy = true;
  if (decode(jpgNew, jpgNewLen, backBuf())) {
    lastError = "";
    backSameJpg = false;
    fromNet = false;
    backReady = true;
  }
  publish();
  busy = false;
}

static bool due() {
  if (!settings.pxChange || front < 0) return false;
  uint32_t per = settings.pxChange * 60;
  if (cur.t && timeValid()) return (uint32_t)time(nullptr) >= cur.t + per;
  if (cur.ms) return millis() - cur.ms >= per * 1000;
  return false;   // Ladezeit unbekannt und keine Uhrzeit: erst nach NTP entscheiden
}

static void fetchNow(int id) {
  if (Matrix::running()) { waitWhy = 1; return; }   // während des Regens nicht stören, später erneut
  // HTTPS braucht rund 45–55 kB internen RAM (mbedTLS darf in dieser Arduino-Version nicht in den PSRAM).
  // Danach muss noch genug für Webserver und WLAN bleiben, sonst ist das Web-UI während des Ladens weg.
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < NEED_FREE || heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 24000) {
    waitWhy = 3;
    return;
  }
  waitWhy = 0;
  busy = true;
  lastTry = millis();
  nxt = Meta();
  nxt.id = id;
  bool ok = download(id);
  if (ok) {
    fetchAuthor();
    nxt.t = timeValid() ? (uint32_t)time(nullptr) : 0;
    nxt.ms = millis();
    if (nxt.ms == 0) nxt.ms = 1;
    ok = decode(jpgNew, jpgNewLen, backBuf());
  }
  if (ok) {
    lastError = "";
    backSameJpg = false;
    fromNet = true;
    backReady = true;
    Serial.printf("[picsum] Bild %d (%s), %u Bytes, dekodiert in %lu ms\n", nxt.id, nxt.author.c_str(), (unsigned)jpgNewLen,
                  (unsigned long)lastDecodeMs);
  } else {
    Serial.printf("[picsum] %s\n", lastError.c_str());
    event("picsum: %s", lastError.c_str());
  }
  publish();
  busy = false;
}

static void taskFn(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    if (!settings.pxOn || backReady) continue;
    if (!ensureBuffers()) { lastError = "zu wenig PSRAM"; publish(); vTaskDelay(pdMS_TO_TICKS(10000)); continue; }
    if (!localTried) continue;   // loop() liest erst die gesicherte Datei
    if (localReady) { decodeLocal(); continue; }
    if (reqRedecode && front >= 0 && jpgCur) {   // nur Helligkeit geändert: vorhandenes JPEG neu dekodieren
      reqRedecode = false;
      busy = true;
      if (decode(jpgCur, jpgCurLen, backBuf())) {
        nxt = cur;
        backSameJpg = true;
        backReady = true;
      }
      publish();
      busy = false;
      continue;
    }
    if (!WiFi.isConnected()) { waitWhy = 2; continue; }
    if (waitWhy == 2) waitWhy = 0;
    bool retryOk = millis() - lastTry > 60000 || !lastTry;   // nach Fehler höchstens einmal pro Minute
    if (reqNext) { reqNext = false; reqRefetch = false; fetchNow(-1); }
    else if (reqRefetch && cur.id >= 0 && retryOk) { reqRefetch = false; fetchNow(cur.id); }
    else if (reqRefetch && cur.id < 0) reqRefetch = false;
    else if (front < 0 && retryOk) fetchNow(-1);   // noch gar kein Bild
    else if (due() && retryOk) fetchNow(-1);
  }
}

// ---------------- Schnittstelle ----------------
void begin() {
  lastOn = settings.pxOn;
  lastBlur = settings.pxBlur;
  lastGray = settings.pxGray;
  lastDark = settings.pxDark;
  // Stack im PSRAM: spart 16 kB internen RAM, den HTTPS dringender braucht
  if (xTaskCreatePinnedToCoreWithCaps(taskFn, "picsum", 16384, nullptr, 1, &task, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)
    xTaskCreatePinnedToCore(taskFn, "picsum", 16384, nullptr, 1, &task, 0);
}

void loop() {
  if (evBuf[0]) {
    char m[96];
    portENTER_CRITICAL(&mux);
    strlcpy(m, evBuf, sizeof(m));
    evBuf[0] = 0;
    portEXIT_CRITICAL(&mux);
    Events::add("%s", m);
  }
  if (settings.pxOn && !localTried) { readLocal(); if (task) xTaskNotifyGive(task); }
  if (!backReady) return;
  if (!settings.pxOn) { backReady = false; return; }   // inzwischen ausgeschaltet: verwerfen
  bool first = front < 0;
  front = front == 0 ? 1 : 0;
  if (!backSameJpg) {
    std::swap(jpgCur, jpgNew);
    std::swap(jpgCurLen, jpgNewLen);
  }
  cur = nxt;
  if (fromNet) { fromNet = false; saveLocal(); }
  backReady = false;   // Task darf jetzt den anderen Puffer füllen
  if (first) Gui::reloadAssets();   // Kacheln werden halbtransparent, Hintergrund erscheint
  else Gui::backgroundChanged();
  if (task) xTaskNotifyGive(task);
}

const lv_image_dsc_t *image() {
  if (!settings.pxOn || front < 0) return nullptr;
  return &dsc[front];
}

void next() {
  reqNext = true;
  lastTry = 0;
  if (task) xTaskNotifyGive(task);
}

void settingsChanged() {
  if (settings.pxBlur != lastBlur || settings.pxGray != lastGray) { reqRefetch = true; lastTry = 0; }
  if (settings.pxDark != lastDark) reqRedecode = true;
  if (settings.pxOn && !lastOn) lastTry = 0;
  lastOn = settings.pxOn;
  lastBlur = settings.pxBlur;
  lastGray = settings.pxGray;
  lastDark = settings.pxDark;
  if (task) xTaskNotifyGive(task);
}

bool currentJpeg(const uint8_t *&data, size_t &len) {
  if (front < 0 || !jpgCur) return false;
  data = jpgCur;
  len = jpgCurLen;
  return true;
}

bool saveToSd(String &file, String &err) {
  if (front < 0 || !jpgCur) { err = "noch kein Bild geladen"; return false; }
  if (!Sd::mounted()) Sd::remount();
  if (!Sd::mounted()) { err = "keine SD-Karte erkannt"; return false; }
  Sd::mkdirs(SD, SD_SLIDES);
  String extra;
  if (settings.pxGray) extra += "-sw";
  if (settings.pxBlur) extra += "-blur" + String(settings.pxBlur);
  file = String(SD_SLIDES "/picsum-") + (cur.id >= 0 ? String(cur.id) : String((uint32_t)esp_random(), HEX)) + extra + ".jpg";
  File f = SD.open(file, FILE_WRITE);
  if (!f) { err = "Datei kann nicht angelegt werden"; Sd::lost(); return false; }
  size_t n = f.write(jpgCur, jpgCurLen);
  f.close();
  if (n != jpgCurLen) { err = "Schreiben fehlgeschlagen (Karte voll?)"; SD.remove(file); return false; }
  return true;
}

void statusJson(JsonObject o) {
  o["on"] = settings.pxOn;
  o["busy"] = busy || reqNext || reqRefetch;
  if (front >= 0) {
    o["id"] = cur.id;
    o["author"] = cur.author;
    if (cur.t) o["loaded"] = cur.t;
    if (settings.pxChange && cur.t) o["next"] = cur.t + settings.pxChange * 60;
    o["bytes"] = jpgCurLen;
    o["decodeMs"] = lastDecodeMs;
  }
  char e[160];
  portENTER_CRITICAL(&mux);
  strlcpy(e, errBuf, sizeof(e));
  portEXIT_CRITICAL(&mux);
  if (e[0]) o["error"] = e;
  static const char *WAIT[] = {"", "wartet, solange der Matrix-Regen läuft", "wartet auf WLAN", ""};
  if (waitWhy == 3)
    o["wait"] = "wartet auf freien Arbeitsspeicher (frei " + String(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10) + " kB, nötig " +
                String(NEED_FREE >> 10) + " kB)";
  else if (waitWhy && waitWhy < 3) o["wait"] = WAIT[waitWhy];
  o["sd"] = Sd::mounted();
  o["online"] = WiFi.isConnected();
}

}  // namespace Picsum
