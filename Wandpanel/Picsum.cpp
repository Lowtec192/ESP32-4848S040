// Zufälliges Hintergrundbild von picsum.photos, vom Panel selbst geladen (siehe Picsum.h).
// Ablauf im Task (Kern 0, niedrige Priorität):
//   https://picsum.photos/480/480.jpg  → 302 auf fastly.picsum.photos/id/<id>/480/480.jpg?hmac=…
//   JPEG in den PSRAM laden, mit TJpgDec (aus LVGL) in den hinteren Puffer dekodieren, abdunkeln,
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
#if __has_include(<libs/tjpgd/tjpgd.h>)
#include <libs/tjpgd/tjpgd.h>
#else
#include <src/libs/tjpgd/tjpgd.h>
#endif
#include <esp_heap_caps.h>

extern const uint8_t ca_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ca_bundle_end[] asm("_binary_x509_crt_bundle_end");

namespace Picsum {

static const int N = SCREEN_W;   // 480 x 480
static const char *JPG_FILE = "/picsum.jpg";
static const char *META_FILE = "/picsum.json";
static const size_t JPG_MAX = 400 * 1024;
static const size_t POOL = 16 * 1024;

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
static String lastError;
static uint32_t lastTry = 0, lastDecodeMs = 0;
static TaskHandle_t task = nullptr;
static bool lastOn = false, lastGray = false;
static uint8_t lastBlur = 0, lastDark = 0;

static bool timeValid() { return time(nullptr) > 1700000000; }

// ---------------- Dekodieren ----------------
struct Dev {
  const uint8_t *p;
  size_t len, pos;
  int S, offX, offY;
  uint16_t *out;
  uint16_t mul;   // Helligkeit * 256
};

static size_t inFn(JDEC *jd, uint8_t *b, size_t n) {
  Dev *d = (Dev *)jd->device;
  n = min(n, d->len - d->pos);
  if (b) memcpy(b, d->p + d->pos, n);
  d->pos += n;
  return n;
}

// mittiger quadratischer Ausschnitt, auf 480 x 480 abgebildet (nächster Nachbar; picsum liefert ohnehin 480 x 480)
static int outFn(JDEC *jd, void *bmp, JRECT *r) {
  Dev *d = (Dev *)jd->device;
  const uint8_t *px = (const uint8_t *)bmp;   // B, G, R
  int w = r->right - r->left + 1;
  for (int y = r->top; y <= r->bottom; y++) {
    int sy = y - d->offY;
    if (sy < 0 || sy >= d->S) continue;
    int dy0 = sy * N / d->S, dy1 = max(dy0 + 1, (sy + 1) * N / d->S);
    const uint8_t *p = px + (size_t)(y - r->top) * w * 3;
    for (int x = r->left; x <= r->right; x++, p += 3) {
      int sx = x - d->offX;
      if (sx < 0 || sx >= d->S) continue;
      int dx0 = sx * N / d->S, dx1 = max(dx0 + 1, (sx + 1) * N / d->S);
      uint8_t b = (p[0] * d->mul) >> 8, g = (p[1] * d->mul) >> 8, rr = (p[2] * d->mul) >> 8;
      uint16_t c = ((rr >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
      for (int dy = dy0; dy < dy1 && dy < N; dy++)
        for (int dx = dx0; dx < dx1 && dx < N; dx++) d->out[(size_t)dy * N + dx] = c;
    }
  }
  return 1;
}

static bool decode(const uint8_t *jpg, size_t len, uint8_t *out) {
  uint8_t *pool = (uint8_t *)heap_caps_malloc(POOL, MALLOC_CAP_SPIRAM);
  if (!pool) { lastError = "zu wenig Speicher"; return false; }
  Dev d = {jpg, len, 0, 0, 0, 0, (uint16_t *)out, (uint16_t)((100 - constrain((int)settings.pxDark, 0, 80)) * 256 / 100)};
  JDEC jd;
  uint32_t t0 = millis();
  JRESULT rc = jd_prepare(&jd, inFn, pool, POOL, &d);
  bool ok = false;
  if (rc != JDR_OK) lastError = "Bild nicht lesbar (nur Baseline-JPEG, Fehler " + String(rc) + ")";
  else {
    d.S = min(jd.width, jd.height);
    d.offX = (jd.width - d.S) / 2;
    d.offY = (jd.height - d.S) / 2;
    if (d.S < N) memset(out, 0, (size_t)N * N * 2);
    rc = jd_decomp(&jd, outFn, 0);
    ok = rc == JDR_OK;
    if (!ok) lastError = "Fehler beim Dekodieren (" + String(rc) + ")";
  }
  heap_caps_free(pool);
  lastDecodeMs = millis() - t0;
  return ok;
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
  String url = id < 0 ? String("https://picsum.photos/") + N + "/" + N + ".jpg"
                      : String("https://picsum.photos/id/") + id + "/" + N + "/" + N + ".jpg";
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
    if (!jpgNew) jpgNew = (uint8_t *)heap_caps_malloc(JPG_MAX, MALLOC_CAP_SPIRAM);
    if (!jpgNew) { lastError = "zu wenig Speicher"; http.end(); return false; }
    BufStream bs(jpgNew, JPG_MAX);
    int n = http.writeToStream(&bs);   // kümmert sich auch um "chunked"
    http.end();
    if (bs.overflow) { lastError = "Bild zu groß"; return false; }
    if (n < 0) { lastError = "Download abgebrochen: " + HTTPClient::errorToString(n); return false; }
    size_t got = bs.len;
    if (got < 200) { lastError = "leere Antwort"; return false; }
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

static void saveLocal() {
  File f = FFat.open(JPG_FILE, FILE_WRITE);
  if (f) { f.write(jpgNew, jpgNewLen); f.close(); }
  JsonDocument d;
  d["id"] = nxt.id;
  d["author"] = nxt.author;
  d["t"] = nxt.t;
  d["blur"] = settings.pxBlur;
  d["gray"] = settings.pxGray;
  f = FFat.open(META_FILE, FILE_WRITE);
  if (f) { serializeJson(d, f); f.close(); }
}

static bool ensureBuffers() {
  size_t fb = (size_t)N * N * 2;
  for (int i = 0; i < 2; i++) {
    if (!buf[i]) buf[i] = (uint8_t *)heap_caps_malloc(fb, MALLOC_CAP_SPIRAM);
    if (!buf[i]) return false;
    memset(&dsc[i], 0, sizeof(lv_image_dsc_t));
    dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc[i].header.cf = LV_COLOR_FORMAT_RGB565;
    dsc[i].header.w = N;
    dsc[i].header.h = N;
    dsc[i].header.stride = N * 2;
    dsc[i].data = buf[i];
    dsc[i].data_size = fb;
  }
  return true;
}

static uint8_t *backBuf() { return buf[front == 0 ? 1 : 0]; }

// gesichertes Bild nach dem Start laden
static void loadLocal() {
  File f = FFat.open(JPG_FILE);
  if (!f || f.size() < 200 || f.size() > JPG_MAX) { if (f) f.close(); return; }
  if (!jpgNew) jpgNew = (uint8_t *)heap_caps_malloc(JPG_MAX, MALLOC_CAP_SPIRAM);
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
  if (decode(jpgNew, jpgNewLen, backBuf())) {
    lastError = "";
    backSameJpg = false;
    backReady = true;
  }
}

static bool due() {
  if (!settings.pxChange || front < 0) return false;
  uint32_t per = settings.pxChange * 60;
  if (cur.t && timeValid()) return (uint32_t)time(nullptr) >= cur.t + per;
  if (cur.ms) return millis() - cur.ms >= per * 1000;
  return false;   // Ladezeit unbekannt und keine Uhrzeit: erst nach NTP entscheiden
}

static void fetchNow(int id) {
  if (Matrix::running()) return;   // während des Regens nicht stören, später erneut
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 55000) {
    lastError = "zu wenig freier Arbeitsspeicher für HTTPS";
    return;
  }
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
    saveLocal();
    backSameJpg = false;
    backReady = true;
    Serial.printf("[picsum] Bild %d (%s), %u Bytes, dekodiert in %lu ms\n", nxt.id, nxt.author.c_str(), (unsigned)jpgNewLen,
                  (unsigned long)lastDecodeMs);
  } else {
    Serial.printf("[picsum] %s\n", lastError.c_str());
  }
  busy = false;
}

static void taskFn(void *) {
  bool triedLocal = false;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    if (!settings.pxOn || backReady) continue;
    if (!ensureBuffers()) { lastError = "zu wenig PSRAM"; vTaskDelay(pdMS_TO_TICKS(10000)); continue; }
    if (!triedLocal) {
      triedLocal = true;
      loadLocal();
      continue;
    }
    if (reqRedecode && front >= 0 && jpgCur) {   // nur Helligkeit geändert: vorhandenes JPEG neu dekodieren
      reqRedecode = false;
      busy = true;
      if (decode(jpgCur, jpgCurLen, backBuf())) {
        nxt = cur;
        backSameJpg = true;
        backReady = true;
      }
      busy = false;
      continue;
    }
    if (!WiFi.isConnected()) continue;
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
  xTaskCreatePinnedToCore(taskFn, "picsum", 10240, nullptr, 1, &task, 0);
}

void loop() {
  if (!backReady) return;
  if (!settings.pxOn) { backReady = false; return; }   // inzwischen ausgeschaltet: verwerfen
  bool first = front < 0;
  front = front == 0 ? 1 : 0;
  if (!backSameJpg) {
    std::swap(jpgCur, jpgNew);
    std::swap(jpgCurLen, jpgNewLen);
  }
  cur = nxt;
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
  if (lastError.length()) o["error"] = lastError;
  o["sd"] = Sd::mounted();
  o["online"] = WiFi.isConnected();
}

}  // namespace Picsum
