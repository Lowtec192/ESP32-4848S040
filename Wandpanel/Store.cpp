#include "Store.h"
#include "config.h"
#include "Link.h"
#include "Sd.h"
#include "Slides.h"
#include "Ota.h"
#include "Gui.h"
#include "Values.h"
#include <map>
#include <math.h>
#include <time.h>

namespace Store {

static bool on = false, hist = false, bak = false, fwOk = false;
static uint32_t last = 0;
static int nSlides = 0;
static bool img = false;

// ---------------- Verläufe ----------------
struct Entry {
  std::vector<float> v;
  bool valid = false;
  uint32_t got = 0, asked = 0, used = 0;   // millis
  int req = 0;                             // offene Anfrage, 0 = keine
};
static std::map<String, Entry> cache;      // "<n>|<Stunden>|<ID>"
static int reqNo = 0;
static const size_t CACHE_MAX = 24;

static void ask(const String &state, float hours, int n, Entry &e) {
  JsonDocument d;
  d["t"] = "histq";
  d["req"] = e.req = ++reqNo;
  d["id"] = state;
  d["h"] = hours;
  d["n"] = n;
  e.asked = stampNow();
  Link::toAdapter(d);
}

bool history() { return on && hist; }

bool series(const String &state, float hours, int n, std::vector<float> &out) {
  out.clear();
  if (!hist || n < 2) return false;   // zwischengespeicherte Verläufe gelten auch bei getrenntem Adapter weiter
  String key = String(n) + "|" + String(hours, 2) + "|" + state;
  auto it = cache.find(key);
  if (it == cache.end()) {
    if (cache.size() >= CACHE_MAX) {   // am längsten nicht gebrauchten Eintrag verwerfen
      auto old = cache.begin();
      for (auto k = cache.begin(); k != cache.end(); ++k)
        if (millis() - k->second.used > millis() - old->second.used) old = k;
      cache.erase(old);
    }
    it = cache.emplace(key, Entry()).first;
  }
  Entry &e = it->second;
  e.used = millis();
  uint32_t maxAge = hours > 48 ? 900000 : 300000;
  bool waiting = e.req && millis() - e.asked < 10000;
  if (on && !waiting && (!e.valid || millis() - e.got > maxAge)) ask(state, hours, n, e);
  if (!e.valid) return false;
  bool any = false;
  for (float f : e.v) any |= !isnan(f);
  if (!any) return false;
  out = e.v;
  double now;
  if (Values::toNumber(Values::get(state, ""), now)) out.back() = (float)now;   // rechts immer der aktuelle Wert
  return true;
}

static void histAnswer(JsonDocument &d) {
  int req = d["req"] | 0;
  for (auto &kv : cache) {
    Entry &e = kv.second;
    if (!req || e.req != req) continue;
    e.req = 0;
    e.got = millis();
    e.valid = true;
    e.v.clear();
    JsonArray a = d["v"];
    e.v.reserve(a.size());
    for (JsonVariant x : a) e.v.push_back(x.is<float>() ? x.as<float>() : NAN);
    Gui::historyArrived(d["id"] | "");
    return;
  }
}

// ---------------- Ereignisse ----------------
static void sendEvents() {
  static uint32_t lastSent = 0;
  if (millis() - lastSent < 2000) return;
  lastSent = millis();
  JsonDocument d;
  d["t"] = "ev";
  JsonArray a = d["list"].to<JsonArray>();
  if (Events::pending(a, 20)) Link::toAdapter(d);   // den Rest beim nächsten Mal
}

// ---------------- Nachrichten ----------------
bool message(const char *t, JsonDocument &d) {
  if (!strcmp(t, "store")) {
    bool had = on && hist;
    on = true;
    hist = d["hist"] | false;
    if (hist && !had) Gui::historyArrived("");   // Diagramme fragen jetzt ihre Verläufe an
    bak = d["bak"] | false;
    last = (uint32_t)((d["last"] | 0LL) / 1000);
    nSlides = d["slides"] | 0;
    img = d["img"] | false;
    fwOk = d["fwOk"] | false;
    if (d["fw"].is<JsonObject>()) Ota::offer(d["fw"]["version"] | "", d["fw"]["size"] | 0, d["fw"]["notes"] | "");
    else if (fwOk) Ota::offer("", 0, "");
    return true;
  }
  if (!strcmp(t, "hist")) { histAnswer(d); return true; }
  if (!strcmp(t, "slide")) {
    Slides::nothing();
    if (d["error"].is<const char *>()) Serial.printf("[diashow] ioBroker: %s\n", d["error"].as<const char *>());
    return true;
  }
  if (!strcmp(t, "img")) { Gui::imageMessage(d); return true; }
  if (!strcmp(t, "bakoffer")) {
    Gui::offerStoreRestore(d["id"] | 0, d["name"] | "", (uint32_t)((d["ts"] | 0LL) / 1000), d["same"] | false);
    return true;
  }
  if (!strcmp(t, "progress")) { Gui::progress(d["text"] | "", d["pct"] | -1); return true; }
  if (!strcmp(t, "fwerr")) { Ota::offerFailed(d["msg"] | "Fehler"); return true; }
  return false;
}

void disconnected() { on = false; }

void loop() {
  if (active()) sendEvents();
}

bool active() { return on; }
bool backup() { return on && bak; }
uint32_t lastBackup() { return last; }
int slides() { return on ? nSlides : 0; }
bool images() { return on && img; }
bool firmware() { return on && fwOk; }

static void simple(const char *t) {
  JsonDocument d;
  d["t"] = t;
  Link::toAdapter(d);
}
void changed() { if (backup()) simple("bak"); }
void requestCheck() { simple("fwcheck"); }
void requestFirmware() { simple("fwq"); }

void requestRestore(int id) {
  JsonDocument d;
  d["t"] = "bakrestore";
  d["id"] = id;
  Link::toAdapter(d);
}

void toJson(JsonObject o) {
  o["on"] = on;
  o["hist"] = on && hist;
  o["bak"] = on && bak;
  o["last"] = last;
  o["slides"] = slides();
}

}  // namespace Store
