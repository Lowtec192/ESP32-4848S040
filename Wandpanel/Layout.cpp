#include "Layout.h"
#include "config.h"
#include <FFat.h>
#include <set>

namespace Layout {

// JSON-Speicher im PSRAM statt im knappen internen RAM
struct SpiRamAllocator : ArduinoJson::Allocator {
  void *allocate(size_t n) override {
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
  }
  void deallocate(void *p) override { heap_caps_free(p); }
  void *reallocate(void *p, size_t n) override {
    void *r = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return r ? r : realloc(p, n);
  }
};
static SpiRamAllocator spiAlloc;
static JsonDocument layoutDoc(&spiAlloc);
static uint32_t rev = 1;
static bool fsMounted = false;

// Vorgabe: die drei Seiten aus dem alten HASPmota-Panel
static const char DEFAULT_LAYOUT[] PROGMEM = R"JSON({
"v":1,"grid":{"cols":4,"rows":4},"theme":{"accent":"#7ac143"},
"pages":[
 {"title":"Zuhause","icon":"home","tiles":[
  {"type":"clock","col":0,"row":0,"w":4,"h":1},
  {"type":"button","col":0,"row":1,"w":2,"h":2,"label":"Licht alles aus","icon":"lightbulb-group-off","state":"0_userdata.0.Zentral.Beleuchtung.Zentral_Aus","value":"true"},
  {"type":"switch","col":2,"row":1,"w":2,"h":2,"label":"Anwesenheit","icon":"home-account","state":"0_userdata.0.Zentral.Anwesend_Abwesend","map":"true=Anwesend;false=Abwesend"},
  {"type":"text","col":0,"row":3,"w":4,"h":1,"text":"Wischen für Heizung und Saugroboter"}
 ]},
 {"title":"Heizung","icon":"radiator","tiles":[
  {"type":"thermostat","col":0,"row":0,"w":4,"h":2,"label":"Schlafzimmer","icon":"bed","state":"zigbee.0.c09b9efffe227af8.local_temperature","target":"0_userdata.0.heizung.schlafzimmer.sollTemp","unit":"°C","decimals":1,"step":0.5,"min":4,"max":30},
  {"type":"thermostat","col":0,"row":2,"w":4,"h":2,"label":"Wohnzimmer","icon":"sofa","state":"zigbee.0.44e2f8fffe3433bf.local_temperature","target":"0_userdata.0.heizung.wohnzimmer.sollTemp","unit":"°C","decimals":1,"step":0.5,"min":4,"max":30}
 ]},
 {"title":"Saugroboter","icon":"robot-vacuum","tiles":[
  {"type":"value","col":0,"row":0,"w":2,"h":1,"label":"Akku","icon":"battery","state":"ecovacs-deebot.0.info.battery","unit":"%"},
  {"type":"value","col":2,"row":0,"w":2,"h":1,"label":"Status","icon":"robot-vacuum","state":"ecovacs-deebot.0.info.cleanstatus"},
  {"type":"button","col":0,"row":1,"w":1,"h":1,"label":"Saugen","icon":"play","state":"ecovacs-deebot.0.control.clean","value":"true"},
  {"type":"button","col":1,"row":1,"w":1,"h":1,"label":"Pause","icon":"pause","state":"ecovacs-deebot.0.control.pause","value":"true"},
  {"type":"button","col":2,"row":1,"w":1,"h":1,"label":"Stop","icon":"stop","state":"ecovacs-deebot.0.control.stop","value":"true"},
  {"type":"button","col":3,"row":1,"w":1,"h":1,"label":"Laden","icon":"battery-charging","state":"ecovacs-deebot.0.control.charge","value":"true"},
  {"type":"button","col":0,"row":2,"w":1,"h":1,"label":"Kante","icon":"chevron-right","state":"ecovacs-deebot.0.control.edge","value":"true"},
  {"type":"button","col":1,"row":2,"w":1,"h":1,"label":"Spot","icon":"target","state":"ecovacs-deebot.0.control.spot","value":"true"},
  {"type":"value","col":0,"row":3,"w":1,"h":1,"label":"Filter","icon":"air-filter","state":"ecovacs-deebot.0.consumable.filter","unit":"%"},
  {"type":"value","col":1,"row":3,"w":1,"h":1,"label":"Bürste","icon":"broom","state":"ecovacs-deebot.0.consumable.main_brush","unit":"%"},
  {"type":"value","col":2,"row":3,"w":1,"h":1,"label":"Seitenbürste","icon":"broom","state":"ecovacs-deebot.0.consumable.side_brush","unit":"%"}
 ]}
]})JSON";

static const char *TYPES[] = {"value", "switch", "button", "thermostat", "clock", "text",
                              "slider", "shutter", "color", "wheel", "chart", "scene", "goto", "alarm", "image", "timer"};

static bool knownType(const char *t) {
  if (!t) return false;
  for (auto k : TYPES)
    if (!strcmp(k, t)) return true;
  return false;
}

// Zeitplan einer Kachel: höchstens 8 Regeln, Werte in gültigen Grenzen (ausgeführt im Adapter)
static void fixSched(JsonObject t) {
  if (!t["sched"].is<JsonObject>()) { t.remove("sched"); return; }
  JsonObject s = t["sched"];
  if (!s["rules"].is<JsonArray>()) s["rules"].to<JsonArray>();
  JsonArray r = s["rules"];
  while (r.size() > 8) r.remove(8);
  for (size_t i = r.size(); i-- > 0;) {
    JsonObject x = r[i];
    const char *k = x["k"] | "t";
    if (x.isNull() || x["a"].isNull() || (strcmp(k, "t") && strcmp(k, "sr") && strcmp(k, "ss"))) { r.remove(i); continue; }
    x["d"] = (int)(x["d"] | 127) & 127;
    if (!strcmp(k, "t")) {
      String hm = x["t"] | "00:00";
      int h = constrain(hm.substring(0, 2).toInt(), 0, 23), m = constrain(hm.substring(hm.indexOf(':') + 1).toInt(), 0, 59);
      char b[6];
      snprintf(b, sizeof(b), "%02d:%02d", h, m);
      x["t"] = b;
      x.remove("o");
    } else {
      x["o"] = constrain((int)(x["o"] | 0), -240, 240);
      x.remove("t");
    }
  }
}

// Prüft und normalisiert ein Layout; err enthält bei Fehler eine Meldung
static bool validate(JsonDocument &d, String &err) {
  if (!d["pages"].is<JsonArray>()) { err = "pages fehlt"; return false; }
  int cols = d["grid"]["cols"] | 4, rows = d["grid"]["rows"] | 4;
  if (cols < 2 || cols > GRID_COLS_MAX || rows < 2 || rows > 6) {
    err = "Raster: 2 bis " + String(GRID_COLS_MAX) + " Spalten und 2 bis 6 Zeilen möglich";
    return false;
  }
  d["grid"]["cols"] = cols;
  d["grid"]["rows"] = rows;
  if (!d["theme"]["accent"].is<const char *>()) d["theme"]["accent"] = "#7ac143";
  // Schnellmenü: bis zu 4 Kacheln in einer Zeile
  if (d["quick"]["tiles"].is<JsonArray>()) {
    JsonArray q = d["quick"]["tiles"];
    while (q.size() > 4) q.remove(4);
    for (JsonObject t : q) {
      if (!knownType(t["type"])) { err = "Schnellmenü: unbekannter Kacheltyp"; return false; }
      int c = constrain((int)(t["col"] | 0), 0, 3);
      t["col"] = c; t["row"] = 0; t["h"] = 1;
      t["w"] = constrain((int)(t["w"] | 1), 1, 4 - c);
    }
  }
  JsonArray pages = d["pages"];
  if (pages.size() == 0) { err = "mindestens eine Seite nötig"; return false; }
  if (pages.size() > 12) { err = "höchstens 12 Seiten"; return false; }
  int pi = 0;
  for (JsonObject p : pages) {
    pi++;
    if (!p["tiles"].is<JsonArray>()) p["tiles"].to<JsonArray>();
    JsonArray tiles = p["tiles"];
    if (tiles.size() > GRID_COLS_MAX * 6) { err = "Seite " + String(pi) + ": höchstens " + String(GRID_COLS_MAX * 6) + " Kacheln"; return false; }
    for (JsonObject t : tiles) {
      if (!knownType(t["type"])) { err = "Seite " + String(pi) + ": unbekannter Kacheltyp"; return false; }
      int c = t["col"] | 0, r = t["row"] | 0, w = t["w"] | 1, h = t["h"] | 1;
      c = constrain(c, 0, cols - 1);
      r = constrain(r, 0, rows - 1);
      w = constrain(w, 1, cols - c);
      h = constrain(h, 1, rows - r);
      t["col"] = c; t["row"] = r; t["w"] = w; t["h"] = h;
      if (t["lines"].is<JsonArray>()) {   // Verlauf: höchstens 4 weitere Linien
        JsonArray l = t["lines"];
        while (l.size() > 4) l.remove(4);
      }
      if (!t["sched"].isNull()) fixSched(t);
    }
  }
  for (JsonObject t : d["quick"]["tiles"].as<JsonArray>())
    if (!t["sched"].isNull()) fixSched(t);
  return true;
}

static bool saveFile(const String &s) {
  if (!fsMounted) return false;
  File f = FFat.open(LAYOUT_FILE ".tmp", FILE_WRITE);
  if (!f) return false;
  size_t n = f.print(s);
  f.close();
  if (n != s.length()) return false;
  FFat.remove(LAYOUT_FILE);
  return FFat.rename(LAYOUT_FILE ".tmp", LAYOUT_FILE);
}

void resetToDefault() {
  layoutDoc.clear();
  deserializeJson(layoutDoc, DEFAULT_LAYOUT);
  String err;
  validate(layoutDoc, err);
  rev++;
}

bool begin() {
  fsMounted = FFat.begin(true);   // beim ersten Start formatieren
  Serial.printf("[fs] FFat %s\n", fsMounted ? "bereit" : "FEHLER");
  if (fsMounted && FFat.exists(LAYOUT_FILE)) {
    File f = FFat.open(LAYOUT_FILE);
    DeserializationError e = deserializeJson(layoutDoc, f);
    f.close();
    String err;
    if (!e && validate(layoutDoc, err)) return true;
    Serial.printf("[layout] Datei fehlerhaft (%s %s), nutze Vorgabe\n", e.c_str(), err.c_str());
  }
  resetToDefault();
  return true;
}

JsonDocument &doc() { return layoutDoc; }

String json() {
  String s;
  serializeJson(layoutDoc, s);
  return s;
}

bool set(const String &json, String &err) {
  JsonDocument d(&spiAlloc);
  DeserializationError e = deserializeJson(d, json);
  if (e) { err = String("JSON: ") + e.c_str(); return false; }
  if (!validate(d, err)) return false;
  String out;
  serializeJson(d, out);
  if (!saveFile(out)) { err = "Speichern fehlgeschlagen"; return false; }
  layoutDoc = d;
  rev++;
  return true;
}

// Änderung am geladenen Layout (z. B. Zeitplan am Panel) speichern, ohne es neu zu laden
bool commit(String &err) {
  String out;
  serializeJson(layoutDoc, out);
  if (!saveFile(out)) { err = "Speichern fehlgeschlagen"; return false; }
  rev++;
  return true;
}

uint32_t revision() { return rev; }

std::vector<String> ids() {
  std::set<String> s;
  for (JsonObject p : layoutDoc["pages"].as<JsonArray>())
    for (JsonObject t : p["tiles"].as<JsonArray>())
    {
      for (const char *k : {"state", "target", "fb", "ct", "mode", "power", "lock", "trig", "rest", "open", "fault"}) {
        const char *v = t[k];
        if (v && *v && strncmp(v, "relay:", 6) != 0) s.insert(String(v));
      }
      for (JsonObject l : t["lines"].as<JsonArray>()) {   // weitere Linien im Verlauf
        const char *v = l["state"];
        if (v && *v) s.insert(String(v));
      }
    }
  for (JsonObject t : layoutDoc["quick"]["tiles"].as<JsonArray>()) {
    for (const char *k : {"state", "target", "fb", "ct", "mode", "power", "lock", "trig", "rest", "open", "fault"}) {
      const char *v = t[k];
      if (v && *v && strncmp(v, "relay:", 6) != 0) s.insert(String(v));
    }
    for (JsonObject l : t["lines"].as<JsonArray>()) {
      const char *v = l["state"];
      if (v && *v) s.insert(String(v));
    }
  }
  const char *sv = layoutDoc["saver"]["state"];
  if (sv && *sv) s.insert(String(sv));
  return std::vector<String>(s.begin(), s.end());
}

// Befehls-Datenpunkt einer Alarmanlage? Den darf die Web-Oberfläche nicht direkt setzen
bool isAlarmCommand(const String &id) {
  auto in = [&](JsonArray a) {
    for (JsonObject t : a)
      if (!strcmp(t["type"] | "", "alarm") && id == (t["state"] | "")) return true;
    return false;
  };
  if (!id.length()) return false;
  for (JsonObject p : layoutDoc["pages"].as<JsonArray>())
    if (in(p["tiles"])) return true;
  return in(layoutDoc["quick"]["tiles"]);
}

bool customized() { return fsMounted && FFat.exists(LAYOUT_FILE); }
bool fsOk() { return fsMounted; }
size_t fsUsed() { return fsMounted ? FFat.usedBytes() : 0; }
size_t fsTotal() { return fsMounted ? FFat.totalBytes() : 0; }

}  // namespace Layout
