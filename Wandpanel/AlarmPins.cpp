#include "AlarmPins.h"
#include "Settings.h"
#include "Layout.h"
#include "Sd.h"
#include <Preferences.h>
#include <map>
#include <vector>

namespace AlarmPins {

static const char *NS = "alarm";
static const int MAX_PINS = 60;

static String lookup(const String &ref) {
  if (ref == "=") return settings.alarmPin;
  JsonDocument d;
  if (deserializeJson(d, settings.alarmPins)) return "";
  return d[ref] | "";
}

Rule rule(const String &ref) {
  if (ref == "-") return FREE;
  if (ref == "=") return settings.alarmPin.length() ? NEEDED : FREE;
  return lookup(ref).length() ? NEEDED : MISSING;
}

// ---------------- Fehlversuche ----------------
// Nach 5 falschen Eingaben in Folge 1 min Sperre, danach jeweils doppelt so lang (höchstens 15 min).
// Die Anzahl liegt im NVS: Strom aus und wieder an hebt die Sperre nicht auf.
struct Guard { int fails = 0; uint32_t from = 0, ms = 0; };
static std::map<String, Guard> guards;

static String keyOf(const String &ref) { return ref == "=" ? String("fails") : "f" + ref; }

static void startLock(Guard &g) {
  g.ms = min(60000UL << min(g.fails - 5, 4), 900000UL);
  g.from = millis();
}
static Guard &guard(const String &ref) {
  auto it = guards.find(ref);
  if (it != guards.end()) return it->second;
  Guard &g = guards[ref];
  Preferences p;
  if (p.begin(NS, true)) {
    g.fails = p.getUChar(keyOf(ref).c_str(), 0);
    p.end();
  }
  if (g.fails >= 5) startLock(g);
  return g;
}
static void store(const String &ref, int n) {
  Preferences p;
  if (!p.begin(NS, false)) return;
  if (n) p.putUChar(keyOf(ref).c_str(), n);
  else p.remove(keyOf(ref).c_str());
  p.end();
}
void resetFails(const String &ref) {
  if (guard(ref).fails) store(ref, 0);
  guards.erase(ref);
}
static int lockLeft(Guard &g) {   // Sekunden
  if (!g.ms) return 0;
  uint32_t e = millis() - g.from;
  if (e >= g.ms) { g.ms = 0; return 0; }
  return (g.ms - e + 999) / 1000;
}
static String lockMsg(int s) { return s > 90 ? "gesperrt, noch " + String((s + 59) / 60) + " min" : "gesperrt, noch " + String(s) + " s"; }

String check(const String &ref, const String &in, const String &what) {
  Guard &g = guard(ref);
  int left = lockLeft(g);
  if (left) return lockMsg(left);
  if (!in.length()) return "PIN eingeben";
  String pin = lookup(ref);
  if (pin.length() && in == pin) {
    if (g.fails) { g.fails = 0; store(ref, 0); }
    return "";
  }
  g.fails = min(g.fails + 1, 250);
  store(ref, g.fails);
  Events::add("Alarmanlage: falsche PIN für „%s“ (%d. Versuch)", what.c_str(), g.fails);
  if (g.fails >= 5) { startLock(g); return lockMsg(lockLeft(g)); }
  return "PIN falsch";
}

// ---------------- Verwaltung ----------------
static bool validId(const char *s) {
  size_t n = strlen(s);
  if (n < 4 || n > 12) return false;   // mit "f" davor höchstens 15 Zeichen (NVS)
  for (; *s; s++)
    if (!isalnum((unsigned char)*s)) return false;
  return true;
}

bool merge(JsonObjectConst pins, String &err) {
  JsonDocument d;
  if (deserializeJson(d, settings.alarmPins) || !d.is<JsonObject>()) d.to<JsonObject>();
  for (JsonPairConst kv : pins) {
    String v = kv.value() | "";
    bool ok = validId(kv.key().c_str()) && v.length() >= 1 && v.length() <= 8;
    for (char ch : v) ok &= isdigit((unsigned char)ch) != 0;
    if (!ok) { err = "PIN: nur Ziffern, 1 bis 8 Stellen"; return false; }
    d[kv.key()] = v;
  }
  if (d.size() > MAX_PINS) { err = "höchstens " + String(MAX_PINS) + " eigene PINs"; return false; }
  settings.alarmPins = "";
  serializeJson(d, settings.alarmPins);
  settings.save();
  return true;
}

void ids(JsonArray out) {
  JsonDocument d;
  if (deserializeJson(d, settings.alarmPins)) return;
  for (JsonPair kv : d.as<JsonObject>()) out.add(kv.key());
}

void prune() {
  JsonDocument d;
  if (deserializeJson(d, settings.alarmPins) || !d.size()) return;
  std::vector<String> used, gone;
  auto walk = [&](JsonArray tiles) {
    for (JsonObject t : tiles)
      for (JsonObject m : t["alarmModes"].as<JsonArray>()) used.push_back(m["pin"] | "");
  };
  for (JsonObject p : Layout::doc()["pages"].as<JsonArray>()) walk(p["tiles"]);
  walk(Layout::doc()["quick"]["tiles"]);
  for (JsonPair kv : d.as<JsonObject>())
    if (std::find(used.begin(), used.end(), String(kv.key().c_str())) == used.end()) gone.push_back(kv.key().c_str());
  if (gone.empty()) return;
  for (auto &g : gone) { d.remove(g); resetFails(g); }
  settings.alarmPins = "";
  serializeJson(d, settings.alarmPins);
  settings.save();
}

}  // namespace AlarmPins
