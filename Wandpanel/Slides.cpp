// Diashow für den Bildschirmschoner: JPEG-Bilder aus /wandpanel/diashow auf der SD-Karte oder vom ioBroker-Adapter.
// Ein eigener Task dekodiert das nächste Bild (TJpgDec aus LVGL, progressive JPEGs mit stb_image) in einen zweiten Puffer,
// skaliert es dabei auf Bildschirmgröße (mittiger Ausschnitt, Mittelwert über alle Quellpixel)
// und meldet es fertig. Die Oberfläche tauscht dann nur noch die Puffer.
// Der Adapter schickt die Bilder schon in Bildschirmgröße (baseline), dann entfällt das Skalieren samt Puffer.
#include "Slides.h"
#include "config.h"
#include "Sd.h"
#include "Store.h"
#include "Link.h"
#include <SD.h>
// Arduino IDE nimmt lvgl/src als Include-Pfad, PlatformIO zusätzlich lvgl/
#if __has_include(<libs/tjpgd/tjpgd.h>)
#include <libs/tjpgd/tjpgd.h>
#else
#include <src/libs/tjpgd/tjpgd.h>
#endif
#include <esp_heap_caps.h>
#include <vector>
#include <algorithm>

// StbJpeg.cpp: progressive JPEGs (z. B. von picsum.photos), die TJpgDec nicht kann
uint8_t *stbJpegDecode(const uint8_t *data, size_t len, int *w, int *h, const char **err);
void stbJpegFree(uint8_t *p);
bool stbJpegInfo(const uint8_t *data, size_t len, int *w, int *h);

namespace Slides {

static const int PW = SCREEN_W, PH = SCREEN_H;   // ganzer Bildschirm
static uint8_t *buf[2] = {nullptr, nullptr};
static lv_image_dsc_t dsc[2];
static uint16_t *acc = nullptr;   // je Zielpixel B, G, R, Anzahl
static uint8_t *pool = nullptr;
static const size_t POOL = 16 * 1024;
static volatile int front = 0;
static volatile bool backReady = false, stopReq = false, running = false;
static TaskHandle_t task = nullptr;
static uint32_t lastShow = 0, intervalMs = 20000;
static bool shuffle = false;
static int imgCount = 0;

// Bilder vom Adapter: der Task meldet Bedarf an, loop() fragt, /api/slide liefert (deliver)
static bool remote = false;
static volatile bool want = false;
static uint8_t *volatile rx = nullptr;
static volatile size_t rxLen = 0;
static uint32_t askedAt = 0;

struct Dev {
  File f;
  const uint8_t *mem = nullptr;   // statt f: Bild liegt im Speicher
  size_t len = 0, pos = 0;
  int SW, SH, offX, offY;         // gezeigter Ausschnitt des Bildes
  uint16_t *direct = nullptr;     // Ausschnitt = Bildschirmgröße: ohne Umweg über acc
};

// größter mittiger Ausschnitt im Seitenverhältnis des Displays
static void crop(int W, int H, int &SW, int &SH, int &offX, int &offY) {
  SW = W;
  SH = (int)((int64_t)W * PH / PW);
  if (SH > H) { SH = H; SW = (int)((int64_t)H * PW / PH); }
  offX = (W - SW) / 2;
  offY = (H - SH) / 2;
}

static size_t inFn(JDEC *jd, uint8_t *b, size_t n) {
  Dev *d = (Dev *)jd->device;
  if (d->mem) {
    n = min(n, d->len - d->pos);
    if (b) memcpy(b, d->mem + d->pos, n);
    d->pos += n;
    return n;
  }
  if (b) return d->f.read(b, n);
  return d->f.seek(d->f.position() + n) ? n : 0;
}

static int outFn(JDEC *jd, void *bmp, JRECT *r) {
  if (stopReq) return 0;   // abbrechen
  Dev *d = (Dev *)jd->device;
  const uint8_t *px = (const uint8_t *)bmp;
  int w = r->right - r->left + 1;
  for (int y = r->top; y <= r->bottom; y++) {
    int sy = y - d->offY;
    if (sy < 0 || sy >= d->SH) continue;
    const uint8_t *p = px + (size_t)(y - r->top) * w * 3;
    if (d->direct) {
      uint16_t *o = d->direct + (size_t)sy * PW;
      for (int x = r->left; x <= r->right; x++, p += 3) {
        int sx = x - d->offX;
        if (sx >= 0 && sx < PW) o[sx] = ((p[2] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[0] >> 3);
      }
      continue;
    }
    int dy0 = sy * PH / d->SH, dy1 = max(dy0 + 1, (sy + 1) * PH / d->SH);
    for (int x = r->left; x <= r->right; x++, p += 3) {
      int sx = x - d->offX;
      if (sx < 0 || sx >= d->SW) continue;
      int dx0 = sx * PW / d->SW, dx1 = max(dx0 + 1, (sx + 1) * PW / d->SW);
      for (int dy = dy0; dy < dy1 && dy < PH; dy++)
        for (int dx = dx0; dx < dx1 && dx < PW; dx++) {
          uint16_t *a = acc + ((size_t)dy * PW + dx) * 4;
          a[0] += p[0];
          a[1] += p[1];
          a[2] += p[2];
          a[3]++;
        }
    }
  }
  return 1;
}

// Ersatzweg für progressive JPEGs: Datei ganz in den PSRAM lesen und mit stb_image dekodieren.
// Braucht grob 6 Byte je Bildpunkt, deshalb nur bis zu der Größe, die der freie PSRAM hergibt.
static bool decodeStb(const String &path, uint8_t *out) {
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  size_t len = f.size();
  if (len < 100 || len > 4 * 1024 * 1024) { f.close(); return false; }
  uint8_t *jpg = (uint8_t *)heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
  if (!jpg) { f.close(); return false; }
  size_t got = f.read(jpg, len);
  f.close();
  int W = 0, H = 0;
  if (got != len || !stbJpegInfo(jpg, len, &W, &H)) { heap_caps_free(jpg); return false; }
  size_t need = (size_t)W * H * 6 + 256 * 1024, avail = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  if (need > avail) {
    Serial.printf("[diashow] %s: progressives JPEG %dx%d zu groß (braucht %u kB, frei %u kB) – beim Hochladen verkleinern\n", path.c_str(),
                  W, H, (unsigned)(need >> 10), (unsigned)(avail >> 10));
    heap_caps_free(jpg);
    return false;
  }
  uint32_t t0 = millis();
  const char *why = nullptr;
  uint8_t *rgb = stbJpegDecode(jpg, len, &W, &H, &why);
  heap_caps_free(jpg);
  if (!rgb) {
    Serial.printf("[diashow] %s: nicht lesbar (%s)\n", path.c_str(), why ? why : "?");
    return false;
  }
  int SW, SH, offX, offY;
  crop(W, H, SW, SH, offX, offY);
  uint16_t *o = (uint16_t *)out;
  for (int y = 0; y < PH && !stopReq; y++) {
    int sy0 = offY + y * SH / PH, sy1 = max(sy0 + 1, offY + (y + 1) * SH / PH);
    for (int x = 0; x < PW; x++) {
      int sx0 = offX + x * SW / PW, sx1 = max(sx0 + 1, offX + (x + 1) * SW / PW);
      uint32_t r = 0, g = 0, b = 0, c = 0;
      for (int sy = sy0; sy < sy1; sy++) {
        const uint8_t *p = rgb + ((size_t)sy * W + sx0) * 3;
        for (int sx = sx0; sx < sx1; sx++, p += 3) { r += p[0]; g += p[1]; b += p[2]; c++; }
      }
      r /= c; g /= c; b /= c;
      o[(size_t)y * PW + x] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    }
    if ((y & 31) == 31) vTaskDelay(1);
  }
  stbJpegFree(rgb);
  if (stopReq) return false;
  Serial.printf("[diashow] %s (%dx%d, progressiv) in %lu ms\n", path.c_str(), W, H, (unsigned long)(millis() - t0));
  return true;
}

// Bild von der Karte (path) oder aus dem Speicher (mem, len)
static bool decode(const String &path, uint8_t *out, const uint8_t *mem = nullptr, size_t len = 0) {
  Dev d;
  if (mem) {
    d.mem = mem;
    d.len = len;
  } else {
    d.f = SD.open(path, FILE_READ);
    if (!d.f) return false;
  }
  JDEC jd;
  JRESULT rc = jd_prepare(&jd, inFn, pool, POOL, &d);
  if (rc != JDR_OK) {
    if (d.f) d.f.close();
    if (rc == JDR_FMT3 && !mem) return decodeStb(path, out);   // progressiv
    Serial.printf("[diashow] %s: kein unterstütztes JPEG (%d)\n", path.c_str(), rc);
    return false;
  }
  int W = jd.width, H = jd.height;
  if (W < 1 || H < 1 || max(W, H) > 7600) {   // Zähler würden überlaufen
    Serial.printf("[diashow] %s: zu groß (%dx%d)\n", path.c_str(), W, H);
    if (d.f) d.f.close();
    return false;
  }
  crop(W, H, d.SW, d.SH, d.offX, d.offY);
  size_t accLen = (size_t)PW * PH * 4 * sizeof(uint16_t);
  if (d.SW == PW && d.SH == PH) {
    d.direct = (uint16_t *)out;
  } else {
    if (!acc) acc = (uint16_t *)heap_caps_malloc(accLen, MALLOC_CAP_SPIRAM);
    if (!acc) {
      Serial.println("[diashow] zu wenig PSRAM zum Skalieren");
      if (d.f) d.f.close();
      return false;
    }
    memset(acc, 0, accLen);
  }
  uint32_t t0 = millis();
  rc = jd_decomp(&jd, outFn, 0);
  if (d.f) d.f.close();
  if (rc != JDR_OK) {
    if (!stopReq) Serial.printf("[diashow] %s: Fehler beim Dekodieren (%d)\n", path.c_str(), rc);
    return false;
  }
  if (!d.direct) {
    uint16_t *o = (uint16_t *)out;
    for (size_t i = 0; i < (size_t)PW * PH; i++) {
      const uint16_t *a = acc + i * 4;
      uint16_t c = a[3] ? a[3] : 1;
      uint8_t b = a[0] / c, g = a[1] / c, rr = a[2] / c;
      o[i] = ((rr >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    }
  }
  Serial.printf("[diashow] %s (%dx%d) in %lu ms\n", path.c_str(), W, H, (unsigned long)(millis() - t0));
  return true;
}

static std::vector<String> listImages() {
  std::vector<String> v;
  if (!Sd::mounted()) return v;
  File dir = SD.open(SD_SLIDES);
  if (!dir || !dir.isDirectory()) return v;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) continue;
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    String l = n;
    l.toLowerCase();
    if (!n.startsWith(".") && (l.endsWith(".jpg") || l.endsWith(".jpeg"))) v.push_back(String(SD_SLIDES "/") + n);
  }
  std::sort(v.begin(), v.end());
  return v;
}

static void taskFn(void *) {
  std::vector<String> files;
  size_t idx = 0;
  int failsInRow = 0;
  while (!stopReq) {
    if (backReady) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    if (remote) {
      if (!rx) { want = true; vTaskDelay(pdMS_TO_TICKS(50)); continue; }
      uint8_t *jpg = rx;
      bool ok = decode("ioBroker", buf[1 - front], jpg, rxLen);
      rx = nullptr;   // ab hier darf das nächste Bild kommen
      heap_caps_free(jpg);
      if (ok) backReady = true; else vTaskDelay(pdMS_TO_TICKS(5000));
      continue;
    }
    if (idx >= files.size()) {   // Liste (neu) einlesen
      files = listImages();
      imgCount = files.size();
      idx = 0;
      if (shuffle && files.size() > 1)
        for (size_t i = files.size() - 1; i > 0; i--) std::swap(files[i], files[esp_random() % (i + 1)]);
      if (files.empty()) { vTaskDelay(pdMS_TO_TICKS(5000)); continue; }
    }
    if (decode(files[idx++], buf[1 - front])) {
      failsInRow = 0;
      backReady = true;
    } else if (++failsInRow >= (int)files.size()) {
      failsInRow = 0;
      vTaskDelay(pdMS_TO_TICKS(10000));   // kein Bild lesbar: später erneut
    }
  }
  running = false;
  vTaskDelete(nullptr);
}

bool start(uint32_t intervalS, bool shuf, const char *source) {
  if (running) return true;
  // automatisch: Karte, wenn dort Bilder liegen, sonst ioBroker
  bool card = strcmp(source, "iobroker") && Sd::mounted() && !listImages().empty();
  if (!card && (!strcmp(source, "sd") || !Store::slides())) return false;
  remote = !card;
  intervalMs = constrain(intervalS, 3u, 3600u) * 1000;
  shuffle = shuf;
  size_t fb = (size_t)PW * PH * 2;
  for (int i = 0; i < 2; i++)
    if (!buf[i]) buf[i] = (uint8_t *)heap_caps_malloc(fb, MALLOC_CAP_SPIRAM);
  if (!pool) pool = (uint8_t *)heap_caps_malloc(POOL, MALLOC_CAP_SPIRAM);
  if (!buf[0] || !buf[1] || !pool) {
    Serial.println("[diashow] zu wenig PSRAM");
    stop();
    return false;
  }
  for (int i = 0; i < 2; i++) {
    memset(&dsc[i], 0, sizeof(lv_image_dsc_t));
    dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc[i].header.cf = LV_COLOR_FORMAT_RGB565;
    dsc[i].header.w = PW;
    dsc[i].header.h = PH;
    dsc[i].header.stride = PW * 2;
    dsc[i].data = buf[i];
    dsc[i].data_size = fb;
  }
  front = 0;
  backReady = false;
  stopReq = false;
  want = false;
  askedAt = 0;
  running = true;
  lastShow = 0;
  // Kern 0, niedrige Priorität: LVGL und Webserver laufen auf Kern 1 ungestört weiter
  if (xTaskCreatePinnedToCore(taskFn, "diashow", 6144, nullptr, 1, &task, 0) != pdPASS) {
    running = false;
    stop();
    return false;
  }
  return true;
}

void stop() {
  if (running) {
    stopReq = true;
    for (int i = 0; i < 300 && running; i++) delay(10);   // Task beendet sich nach dem aktuellen Block
  }
  if (running) return;   // hängt noch: Speicher lieber behalten
  for (int i = 0; i < 2; i++) { heap_caps_free(buf[i]); buf[i] = nullptr; }
  heap_caps_free(acc); acc = nullptr;
  heap_caps_free(pool); pool = nullptr;
  if (rx) { heap_caps_free(rx); rx = nullptr; }
  backReady = false;
}

// aus der Hauptschleife: nächstes Bild beim Adapter bestellen
void loop() {
  if (!running || !remote || !want || rx) return;
  if (askedAt && millis() - askedAt < 30000) return;   // Antwort steht noch aus
  if (!Store::active()) return;
  askedAt = stampNow();
  JsonDocument d;
  d["t"] = "slideq";
  d["w"] = PW;
  d["h"] = PH;
  d["shuffle"] = shuffle;
  Link::toAdapter(d);
}

bool deliver(uint8_t *jpg, size_t len) {
  if (!running || !remote || !want || rx) return false;
  askedAt = 0;
  want = false;
  rxLen = len;
  rx = jpg;   // zuletzt: darauf wartet der Task
  return true;
}

void nothing() { if (want) askedAt = stampNow(); }   // in 30 s noch einmal fragen

const lv_image_dsc_t *poll() {
  if (!running || !backReady) return nullptr;
  if (lastShow && millis() - lastShow < intervalMs) return nullptr;
  front = 1 - front;
  backReady = false;   // Task darf jetzt den alten Puffer füllen
  lastShow = millis();
  return &dsc[front];
}

bool active() { return running; }
int count() { return imgCount ? imgCount : (int)listImages().size(); }

}  // namespace Slides
