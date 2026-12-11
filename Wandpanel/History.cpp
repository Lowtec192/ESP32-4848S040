#include "History.h"
#include "config.h"
#include "Sd.h"
#include <SD.h>
#include <map>
#include <math.h>
#include <time.h>
#include <esp_heap_caps.h>

namespace History {

struct Rec {
  uint32_t slot;   // epoch / 300; passt der Wert nicht zum erwarteten Slot, ist der Eintrag alt
  float v;
};
struct Acc {
  uint32_t slot = 0;
  double sum = 0;
  uint32_t n = 0;
};
static std::map<String, Acc> acc;

static uint32_t nowSlot() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)(t / SLOT_S) : 0;
}

static String pathOf(const String &state) {
  uint32_t h = 2166136261u;   // FNV-1a wie beim groben Verlauf
  for (char ch : state) { h ^= (uint8_t)ch; h *= 16777619u; }
  char p[64];
  snprintf(p, sizeof(p), SD_HIST "/%08lx.r5", (unsigned long)h);
  return p;
}

// Ringdatei einmalig mit Nullen anlegen (Slot 0 = leer)
static bool ensureFile(const String &path) {
  if (SD.exists(path)) {
    File f = SD.open(path, FILE_READ);
    bool ok = f && f.size() == SLOTS * sizeof(Rec);
    f.close();
    if (ok) return true;
    SD.remove(path);
  }
  Sd::mkdirs(SD, SD_HIST);
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;
  uint8_t *z = (uint8_t *)heap_caps_calloc(1, 4096, MALLOC_CAP_SPIRAM);
  if (!z) { f.close(); return false; }
  size_t left = SLOTS * sizeof(Rec);
  bool ok = true;
  while (left && ok) {
    size_t n = min(left, (size_t)4096);
    ok = f.write(z, n) == n;
    left -= n;
  }
  heap_caps_free(z);
  f.close();
  return ok;
}

static void writeSlot(const String &state, uint32_t slot, float v) {
  if (!Sd::mounted()) return;
  String path = pathOf(state);
  if (!ensureFile(path)) { Sd::lost(); return; }
  File f = SD.open(path, "r+");
  if (!f) { Sd::lost(); return; }
  Rec r{slot, v};
  f.seek((slot % SLOTS) * sizeof(Rec));
  f.write((uint8_t *)&r, sizeof(r));
  f.close();
}

bool sample(const String &state, double v) {
  uint32_t s = nowSlot();
  if (!s || isnan(v)) return false;
  Acc &a = acc[state];
  bool wrote = false;
  if (a.slot != s) {
    if (a.n) {
      writeSlot(state, a.slot, (float)(a.sum / a.n));
      wrote = true;
    }
    a.slot = s;
    a.sum = 0;
    a.n = 0;
  }
  a.sum += v;
  a.n++;
  return wrote;
}

bool available(const String &state) {
  return Sd::mounted() && nowSlot() && SD.exists(pathOf(state));
}

bool series(const String &state, float hours, int n, std::vector<float> &out) {
  out.clear();
  uint32_t end = nowSlot();
  if (!end || !Sd::mounted() || n < 2) return false;
  uint32_t span = max((uint32_t)2, (uint32_t)lroundf(hours * 3600 / SLOT_S));
  if (span > SLOTS) span = SLOTS;
  if ((uint32_t)n > span) n = span;
  String path = pathOf(state);
  File f = SD.open(path, FILE_READ);
  if (!f || f.size() != SLOTS * sizeof(Rec)) return false;
  Rec *buf = (Rec *)heap_caps_malloc(span * sizeof(Rec), MALLOC_CAP_SPIRAM);
  if (!buf) { f.close(); return false; }
  // Slots [start, end] lesen, ggf. in zwei Stücken (Ringanfang)
  uint32_t start = end - span + 1;
  uint32_t i0 = start % SLOTS, first = min(span, SLOTS - i0);
  f.seek(i0 * sizeof(Rec));
  size_t got = f.read((uint8_t *)buf, first * sizeof(Rec));
  if (first < span) {
    f.seek(0);
    got += f.read((uint8_t *)(buf + first), (span - first) * sizeof(Rec));
  }
  f.close();
  if (got != span * sizeof(Rec)) { heap_caps_free(buf); return false; }
  // laufender Slot noch nicht geschrieben: aus dem Zwischenstand
  auto it = acc.find(state);
  if (it != acc.end() && it->second.slot == end && it->second.n) buf[span - 1] = {end, (float)(it->second.sum / it->second.n)};
  bool any = false;
  out.resize(n);
  for (int b = 0; b < n; b++) {
    uint32_t from = (uint64_t)b * span / n, to = (uint64_t)(b + 1) * span / n;
    double s = 0;
    uint32_t c = 0;
    for (uint32_t k = from; k < to; k++)
      if (buf[k].slot == start + k && !isnan(buf[k].v)) { s += buf[k].v; c++; }
    out[b] = c ? (float)(s / c) : NAN;
    any |= c > 0;
  }
  heap_caps_free(buf);
  return any;
}

}  // namespace History
