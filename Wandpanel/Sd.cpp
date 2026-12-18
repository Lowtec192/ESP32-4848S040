#include "Sd.h"
#include "config.h"
#include "Gui.h"
#include <SD.h>
#include <SPI.h>
#include <esp_heap_caps.h>
#include <vector>
#include <stdarg.h>
#include <time.h>

namespace Sd {

#if HAS_SD
static SPIClass sdSpi(FSPI);
#endif
static bool ok = false;
static uint32_t lastTry = 0, lastProbe = 0;

#if HAS_SD
static bool tryMount() {
  static bool spiStarted = false;
  if (!spiStarted) {
    // CS des Displays bleibt oben: der ST7701 hängt an denselben SCK/MOSI-Leitungen
    pinMode(PIN_LCD_CS, OUTPUT);
    digitalWrite(PIN_LCD_CS, HIGH);
    sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    spiStarted = true;
  }
  for (uint32_t hz : {20000000UL, 8000000UL}) {
    if (SD.begin(PIN_SD_CS, sdSpi, hz, "/sd", 8)) {
      if (SD.cardType() != CARD_NONE) {
        ok = true;
        Serial.printf("[sd] Karte eingebunden: %llu MB, %llu MB belegt (%lu MHz)\n", SD.totalBytes() >> 20,
                      SD.usedBytes() >> 20, (unsigned long)(hz / 1000000));
        return true;
      }
      SD.end();
    }
  }
  return false;
}
#else
static bool tryMount() { return false; }   // kein Steckplatz: die SD-Pins gehören hier dem Display
#endif

void begin() {
  lastTry = millis();
  if (tryMount()) Events::add("SD-Karte eingebunden (%llu MB)", SD.totalBytes() >> 20);
  else Serial.println("[sd] keine Karte");
}

bool mounted() { return ok; }

bool remount() {
  if (ok) SD.end();
  ok = false;
  lastTry = millis();
  bool r = tryMount();
  if (r) Events::add("SD-Karte eingebunden (%llu MB)", SD.totalBytes() >> 20);
  return r;
}

void lost() {
  if (!ok) return;
  SD.end();
  ok = false;
  Serial.println("[sd] Karte nicht mehr lesbar");
  Events::add("SD-Karte entfernt oder nicht lesbar");
}

void loop() {
  // Einbinden blockiert ohne Karte kurz, daher nur bei abgedunkeltem Bildschirm
  if (Gui::sleepLevel() == 0) return;
  uint32_t now = millis();
  if (!ok && now - lastTry > 30000) {
    lastTry = now;
    if (tryMount()) Events::add("SD-Karte eingesteckt (%llu MB)", SD.totalBytes() >> 20);
  } else if (ok && now - lastProbe > 60000) {
    lastProbe = now;
    File r = SD.open("/");
    if (!r) lost();
  }
}

fs::FS &fs() { return SD; }
uint64_t total() { return ok ? SD.totalBytes() : 0; }
uint64_t used() { return ok ? SD.usedBytes() : 0; }

void toJson(JsonObject o) {
  o["slot"] = (bool)HAS_SD;
  o["mounted"] = ok;
  if (ok) {
    o["total"] = SD.totalBytes();
    o["used"] = SD.usedBytes();
    static const char *T[] = {"keine", "MMC", "SD", "SDHC", "unbekannt"};
    uint8_t t = SD.cardType();
    o["type"] = T[t < 5 ? t : 4];
  }
}

bool mkdirs(fs::FS &f, const String &dir) {
  if (!dir.length() || dir == "/") return true;
  if (f.exists(dir)) return true;
  int slash = dir.lastIndexOf('/');
  if (slash > 0 && !mkdirs(f, dir.substring(0, slash))) return false;
  return f.mkdir(dir);
}

bool copyFile(fs::FS &src, const String &from, fs::FS &dst, const String &to) {
  File in = src.open(from, FILE_READ);
  if (!in || in.isDirectory()) return false;
  int slash = to.lastIndexOf('/');
  if (slash > 0) mkdirs(dst, to.substring(0, slash));
  File out = dst.open(to, FILE_WRITE);
  if (!out) return false;
  uint8_t *buf = (uint8_t *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM);
  bool good = buf != nullptr;
  while (good) {
    int n = in.read(buf, 8192);
    if (n <= 0) break;
    if (out.write(buf, n) != (size_t)n) good = false;
  }
  heap_caps_free(buf);
  size_t expect = in.size();
  in.close();
  out.close();
  return good && dst.open(to).size() == expect;
}

bool removeTree(fs::FS &f, const String &path) {
  File e = f.open(path);
  if (!e) return false;
  if (!e.isDirectory()) {
    e.close();
    return f.remove(path);
  }
  std::vector<String> kids;
  for (File c = e.openNextFile(); c; c = e.openNextFile()) {
    String n = c.name();
    kids.push_back(path + (path.endsWith("/") ? "" : "/") + n.substring(n.lastIndexOf('/') + 1));
  }
  e.close();
  bool good = true;
  for (auto &k : kids) good &= removeTree(f, k);
  return f.rmdir(path) && good;
}

}  // namespace Sd

// ---------------- Ereignisprotokoll ----------------
namespace Events {

static const int RING = 150, LEN = 112;
static char (*ring)[LEN] = nullptr;
static uint32_t at[RING];               // millis() je Eintrag
static uint32_t seq = 0, written = 0;   // Anzahl aller Einträge / davon auf die Karte geschrieben
static uint32_t reported = 0;           // davon an den ioBroker-Adapter gemeldet

static void stamp(char *out, size_t n) {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  if (tm.tm_year > 120) {
    strftime(out, n, "%Y-%m-%d %H:%M:%S", &tm);
  } else {
    uint32_t s = millis() / 1000;
    snprintf(out, n, "Start+%02lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
  }
}

static void flushToCard() {
  if (!Sd::mounted() || written == seq) return;
  if (seq - written > (uint32_t)RING) written = seq - RING;
  Sd::mkdirs(SD, SD_LOG);
  const char *path = SD_LOG "/ereignisse.log";
  File f = SD.open(path, FILE_APPEND);
  if (!f) { Sd::lost(); return; }
  for (; written < seq; written++) {
    f.print(ring[written % RING]);
    f.print('\n');
  }
  size_t sz = f.size();
  f.close();
  if (sz > 256 * 1024) {   // einfache Rotation: eine alte Datei behalten
    SD.remove(SD_LOG "/ereignisse.1.log");
    SD.rename(path, SD_LOG "/ereignisse.1.log");
  }
}

void add(const char *fmt, ...) {
  if (!ring) ring = (char(*)[LEN])heap_caps_calloc(RING, LEN, MALLOC_CAP_SPIRAM);
  char msg[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  // beim Abschneiden kein halbes UTF-8-Zeichen stehen lassen (wäre ungültiges JSON)
  size_t n = strlen(msg), k = n;
  while (k && ((uint8_t)msg[k - 1] & 0xC0) == 0x80) k--;
  if (k && (uint8_t)msg[k - 1] >= 0xC0) {
    uint8_t c = msg[k - 1];
    size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
    if (n - (k - 1) < need) msg[k - 1] = 0;
  }
  char ts[24];
  stamp(ts, sizeof(ts));
  Serial.printf("[ereignis] %s\n", msg);
  if (!ring) return;
  snprintf(ring[seq % RING], LEN, "%s  %s", ts, msg);
  at[seq % RING] = millis();
  seq++;
  flushToCard();
}

bool pending(JsonArray a, int max) {
  time_t now = time(nullptr);
  if (!ring || reported == seq || now < 1700000000) return false;   // Zeitpunkt erst mit gültiger Uhr berechenbar
  if (seq - reported > (uint32_t)RING) reported = seq - RING;
  for (; reported < seq && max > 0; reported++, max--) {
    JsonObject o = a.add<JsonObject>();
    const char *s = ring[reported % RING], *m = strstr(s, "  ");
    o["t"] = (long long)now * 1000 - (long long)(millis() - at[reported % RING]);
    o["m"] = m ? m + 2 : s;
  }
  return true;
}

void toJson(JsonArray a) {
  if (!ring) return;
  uint32_t from = seq > (uint32_t)RING ? seq - RING : 0;
  for (uint32_t i = from; i < seq; i++) a.add(ring[i % RING]);
}

}  // namespace Events
