#include "Link.h"
#include "Sd.h"
#include "config.h"
#include "Settings.h"
#include "Layout.h"
#include "Values.h"
#include "Gui.h"
#include "Board.h"
#include "Ota.h"
#include "Store.h"
#include <WebSocketsServer.h>
#include <ArduinoJson.h>

namespace Link {

static WebSocketsServer ws(WS_PORT);
static const uint8_t MAXC = WEBSOCKETS_SERVER_CLIENT_MAX;
enum Role : uint8_t { R_NONE, R_ADAPTER, R_UI };
static Role roles[MAXC] = {R_NONE};
static String token;
static uint32_t lastMsg = 0;

static void sendJson(int num, JsonDocument &d) {
  String s;
  serializeJson(d, s);
  if (num < 0) {
    for (uint8_t i = 0; i < MAXC; i++)
      if (roles[i] != R_NONE) ws.sendTXT(i, s);
  } else {
    ws.sendTXT(num, s);
  }
}

static void sendToRole(Role r, JsonDocument &d) {
  String s;
  serializeJson(d, s);
  for (uint8_t i = 0; i < MAXC; i++)
    if (roles[i] == r) ws.sendTXT(i, s);
}

static void fillIds(JsonDocument &d) {
  JsonArray a = d["ids"].to<JsonArray>();
  for (auto &id : Layout::ids()) a.add(id);
  JsonArray t = d["titles"].to<JsonArray>();   // Seitennamen für den Adapter
  for (JsonObject p : Layout::doc()["pages"].as<JsonArray>()) t.add(p["title"] | "");
}

// Zustand fürs Panel-Objekt im Adapter; wird bei jeder Änderung geschickt
static void fillStatus(JsonDocument &d) {
  d["t"] = "st";
  d["page"] = Gui::page();
  d["sleep"] = Gui::sleepLevel();
  d["brightness"] = settings.brightness;
  d["backlight"] = Board::backlight();
  d["sd"] = Sd::mounted();
  d["update"] = Ota::available() ? Ota::latestVersion() : String("");
  if (settings.relays) {
    JsonArray r = d["relays"].to<JsonArray>();
    for (int i = 0; i < RELAY_COUNT; i++) r.add(Board::relayGet(i));
  }
}
static String lastStatus;

static void sendInfo(uint8_t num) {
  JsonDocument d;
  d["t"] = "info";
  d["device"] = DEVICE_TYPE;
  d["version"] = FW_VERSION;
  d["board"] = BOARD_ID;
  d["w"] = SCREEN_W;
  d["h"] = SCREEN_H;
  d["name"] = settings.name;
  d["serial"] = chipSuffix();
  d["store"] = Store::PROTO;
  d["fw"] = FW_FILE;
  d["fresh"] = !Layout::customized();
  d["rev"] = Layout::revision();
  d["page"] = Gui::page();
  d["pages"] = Gui::pageCount();
  fillIds(d);
  sendJson(num, d);
  if (roles[num] == R_ADAPTER) {
    JsonDocument st;
    fillStatus(st);
    sendJson(num, st);
  }
  if (roles[num] == R_UI) {
    JsonDocument v;
    v["t"] = "vals";
    JsonObject o = v["v"].to<JsonObject>();
    for (auto &kv : Values::all()) o[kv.first] = kv.second;
    sendJson(num, v);
  }
}

// Wert von außen setzen; relay:N schaltet direkt das Relais
static void applyValue(const String &id, const String &val) {
  if (id.startsWith("relay:")) {
    int n = id.substring(6).toInt();
    if (n >= 1 && n <= RELAY_COUNT) Board::relaySet(n - 1, Values::isTrue(val));
  }
  Values::set(id, val);
}

static void handle(uint8_t num, const char *payload, size_t len) {
  // Antwort des Adapters auf eine Datenpunkt-Suche: ungeparst an das Web-UI weiterreichen.
  // Der Adapter schreibt "t" und "to" immer zuerst: {"t":"objr","to":3,...}, ebenso "iobr" (Sicherungen usw.)
  static const char *const PASS[] = {"{\"t\":\"objr\",\"to\":", "{\"t\":\"iobr\",\"to\":"};
  for (const char *pre : PASS) {
    size_t pl = strlen(pre);
    if (roles[num] != R_ADAPTER || len <= pl || strncmp(payload, pre, pl)) continue;
    int to = atoi(payload + pl);
    if (to >= 0 && to < MAXC && roles[to] == R_UI) ws.sendTXT(to, payload, len);
    lastMsg = millis();
    return;
  }
  JsonDocument d;
  if (deserializeJson(d, payload, len)) return;
  const char *t = d["t"] | "";
  if (!strcmp(t, "hello")) {
    const char *role = d["role"] | "adapter";
    const char *key = d["key"] | "";
    bool isUi = !strcmp(role, "ui");
    bool ok = isUi ? (token == key || !settings.webPass.length())
                   : (!settings.apiKey.length() || settings.apiKey == key);
    if (!ok) {
      ws.sendTXT(num, "{\"t\":\"error\",\"msg\":\"Schlüssel falsch\"}");
      ws.disconnect(num);
      return;
    }
    roles[num] = isUi ? R_UI : R_ADAPTER;
    Serial.printf("[ws] #%u angemeldet als %s\n", num, isUi ? "Web-UI" : "Adapter");
    if (!isUi) Events::add("ioBroker-Adapter verbunden");
    sendInfo(num);
    return;
  }
  if (roles[num] == R_NONE) return;
  if (roles[num] == R_ADAPTER) {
    lastMsg = millis();
    if (Store::message(t, d)) return;
  }

  if (!strcmp(t, "val")) {
    applyValue(d["id"] | "", d["val"].is<const char *>() ? String(d["val"].as<const char *>()) : d["val"].as<String>());
  } else if (!strcmp(t, "vals")) {
    for (JsonPair kv : d["v"].as<JsonObject>())
      applyValue(kv.key().c_str(), kv.value().as<String>());
  } else if (!strcmp(t, "set")) {           // Web-UI bedient wie am Panel
    String id = d["id"] | "", val = d["val"].as<String>();
    if (Layout::isAlarmCommand(id)) { Events::add("Alarmanlage: Schalten über die Web-Oberfläche abgelehnt"); return; }
    applyValue(id, val);
    if (!id.startsWith("relay:")) sendSet(id, val);
  } else if (!strcmp(t, "page")) {
    Gui::showPage(d["page"] | 0);
    Gui::wake();
  } else if (!strcmp(t, "tp") && roles[num] == R_UI) {   // {"t":"tp","x":120,"y":300,"d":1} Finger aus der Weboberfläche
    Gui::remoteTouch(d["x"] | 0, d["y"] | 0, (d["d"] | 0) != 0);
  } else if (!strcmp(t, "wake")) {
    Gui::wake();
  } else if (!strcmp(t, "toast")) {
    Gui::wake();
    Gui::toast(d["text"] | "", d["ms"] | 3000);
  } else if (!strcmp(t, "screen")) {          // {"t":"screen","on":false}
    if (d["on"] | true) Gui::wake(); else Gui::screenOff();
  } else if (!strcmp(t, "brightness")) {      // {"t":"brightness","v":60}
    settings.brightness = constrain((int)(d["v"] | 80), 5, 100);
    settings.save();
    Board::panelResync();
    Gui::wake();
  } else if ((!strcmp(t, "objq") || !strcmp(t, "iobq")) && roles[num] == R_UI) {   // Datenpunkt-Suche, Sicherungen
    bool obj = !strcmp(t, "objq");
    d["to"] = num;
    if (!toAdapter(d)) {
      JsonDocument r;
      r["t"] = obj ? "objr" : "iobr";
      r["req"] = d["req"];
      r["error"] = "Kein ioBroker-Adapter verbunden";
      sendJson(num, r);
    }
  } else if (!strcmp(t, "sched") && roles[num] == R_ADAPTER) {   // nächste Schaltzeiten der Zeitpläne
    Gui::schedMessage(d);
  } else if (!strcmp(t, "relay")) {           // {"t":"relay","n":1,"on":true}
    int n = d["n"] | 0;
    if (settings.relays && n >= 1 && n <= RELAY_COUNT) applyValue("relay:" + String(n), (d["on"] | false) ? "true" : "false");
  }
}

static void onEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t len) {
  if (num >= MAXC) return;
  switch (type) {
    case WStype_CONNECTED:
      roles[num] = R_NONE;
      break;
    case WStype_DISCONNECTED:
      if (roles[num] != R_NONE) Serial.printf("[ws] #%u getrennt\n", num);
      if (roles[num] == R_ADAPTER) Events::add("ioBroker-Adapter getrennt");
      roles[num] = R_NONE;
      if (!adapterConnected()) Store::disconnected();
      break;
    case WStype_TEXT:
      handle(num, (const char *)payload, len);
      break;
    default:
      break;
  }
}

void begin() {
  token = String((uint32_t)esp_random(), HEX) + String((uint32_t)esp_random(), HEX);
  ws.begin();
  ws.onEvent(onEvent);
  ws.enableHeartbeat(15000, 4000, 2);
}

void sendPalm() {
  for (uint8_t i = 0; i < MAXC; i++)
    if (roles[i] == R_ADAPTER) ws.sendTXT(i, "{\"t\":\"palm\"}");
}

void loop() {
  ws.loop();
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck < 500 || !adapterConnected()) return;
  lastCheck = millis();
  JsonDocument d;
  fillStatus(d);
  String s;
  serializeJson(d, s);
  if (s == lastStatus) return;
  lastStatus = s;
  for (uint8_t i = 0; i < MAXC; i++)
    if (roles[i] == R_ADAPTER) ws.sendTXT(i, s);
}

bool toAdapter(JsonDocument &d) {
  String s;
  serializeJson(d, s);
  for (uint8_t i = 0; i < MAXC; i++)
    if (roles[i] == R_ADAPTER && ws.sendTXT(i, s)) return true;
  return false;
}

void sendSet(const String &id, const String &val) {
  JsonDocument d;
  d["t"] = "set";
  d["id"] = id;
  d["val"] = val;
  sendToRole(R_ADAPTER, d);
}

void sendValue(const String &id, const String &val) {
  JsonDocument d;
  d["t"] = "val";
  d["id"] = id;
  d["val"] = val;
  sendToRole(R_UI, d);
}

void sendPage(int page) {
  JsonDocument d;
  d["t"] = "page";
  d["page"] = page;
  sendJson(-1, d);
}

void sendIds() {
  JsonDocument d;
  d["t"] = "ids";
  d["rev"] = Layout::revision();
  fillIds(d);
  sendJson(-1, d);
}

bool adapterConnected() {
  for (uint8_t i = 0; i < MAXC; i++)
    if (roles[i] == R_ADAPTER) return true;
  return false;
}

uint8_t clientCount() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAXC; i++)
    if (roles[i] != R_NONE) n++;
  return n;
}

uint32_t lastAdapterMsg() { return lastMsg; }
String uiToken() { return token; }

}  // namespace Link
