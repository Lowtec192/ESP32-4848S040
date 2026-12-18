#include "Net.h"
#include "config.h"
#include "Settings.h"
#include "Gui.h"
#include "Board.h"
#include "Sd.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <algorithm>

namespace Net {

static DNSServer dns;
static bool ap = false;
static bool everConnected = false;
static bool wasConnected = false;
static bool mdnsUp = false;
static uint32_t staStart = 0, connectedSince = 0;
static String apName;
static bool scanning = false;
static String tSsid, tPass;
static uint8_t tState = 0;
static uint32_t tStart = 0;

static void testLoop();

static void startAp() {
  if (ap) return;
  apName = String(AP_PREFIX) + chipSuffix().substring(2);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str());
  dns.start(53, "*", WiFi.softAPIP());
  ap = true;
  Serial.printf("[wifi] Einrichtungs-AP %s, %s\n", apName.c_str(), WiFi.softAPIP().toString().c_str());
  Gui::showSetup(apName, WiFi.softAPIP().toString());
}

static void stopAp() {
  if (!ap) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  ap = false;
  Serial.println("[wifi] Einrichtungs-AP beendet");
}

static void startMdns() {
  MDNS.end();
  String host = settings.effectiveHostname();
  if (!MDNS.begin(host.c_str())) return;
  MDNS.addService("http", "tcp", HTTP_PORT);
  MDNS.addServiceTxt("http", "tcp", "device", DEVICE_TYPE);
  MDNS.addServiceTxt("http", "tcp", "version", FW_VERSION);
  MDNS.addServiceTxt("http", "tcp", "board", BOARD_ID);
  MDNS.addServiceTxt("http", "tcp", "ws", String(WS_PORT));
  MDNS.addServiceTxt("http", "tcp", "name", settings.name);
  mdnsUp = true;
}

static void startSta() {
  WiFi.setHostname(settings.effectiveHostname().c_str());
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  if (settings.ssid.length()) {
    WiFi.begin(settings.ssid.c_str(), settings.wifiPass.c_str());
    Serial.printf("[wifi] verbinde mit %s\n", settings.ssid.c_str());
  }
  staStart = millis();
}

void begin() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  configTzTime(settings.tz.c_str(), settings.ntp.c_str());
  startSta();
  if (!settings.ssid.length()) startAp();
}

void reconnect() {
  WiFi.disconnect(false);
  delay(100);
  configTzTime(settings.tz.c_str(), settings.ntp.c_str());
  startSta();
}

void loop() {
  if (ap) dns.processNextRequest();
  testLoop();
  bool c = WiFi.status() == WL_CONNECTED;
  if (c && !wasConnected) {
    everConnected = true;
    connectedSince = millis();
    Serial.printf("[wifi] verbunden, IP %s, RSSI %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    startMdns();
    if (!ap) Gui::showMain();
    Events::add("WLAN %s verbunden, IP %s", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
  if (!c && wasConnected) Events::add("WLAN-Verbindung verloren");
  wasConnected = c;
  // Nach erfolgreicher Verbindung den AP noch kurz offen lassen, damit die Einrichtungsseite die neue IP anzeigen kann
  if (ap && c && millis() - connectedSince > 30000) {
    stopAp();
    Gui::showMain();
  }
  // Seit dem Start nie verbunden -> nach 20 s Einrichtungs-AP
  if (!ap && !everConnected && !c && millis() - staStart > 20000) startAp();
}

void scanStart() {
  if (scanning) return;
  WiFi.scanDelete();
  scanning = WiFi.scanNetworks(true, false) == WIFI_SCAN_RUNNING;
}

bool scanDone(std::vector<Found> &out) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return false;
  scanning = false;
  out.clear();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (auto &f : out)
      if (f.ssid == s) dup = true;
    if (!dup) out.push_back({s, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();
  std::sort(out.begin(), out.end(), [](const Found &a, const Found &b) { return a.rssi > b.rssi; });
  return true;
}

void testConnect(const String &ssid, const String &pass) {
  tSsid = ssid;
  tPass = pass;
  tState = 1;
  tStart = millis();
  Serial.printf("[wifi] teste %s\n", ssid.c_str());
  WiFi.disconnect(false);
  delay(50);
  WiFi.begin(ssid.c_str(), pass.c_str());
}

uint8_t testState() { return tState; }

static void testLoop() {
  if (tState != 1) return;
  if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == tSsid) {
    settings.ssid = tSsid;
    settings.wifiPass = tPass;
    settings.save();
    Board::panelResync();
    tState = 2;
    Serial.println("[wifi] neues Netz übernommen");
  } else if (millis() - tStart > 20000) {
    tState = 3;
    Serial.println("[wifi] Test fehlgeschlagen, zurück zum alten Netz");
    WiFi.disconnect(false);
    delay(50);
    if (settings.ssid.length()) WiFi.begin(settings.ssid.c_str(), settings.wifiPass.c_str());
  }
}

bool connected() { return WiFi.status() == WL_CONNECTED; }
bool apActive() { return ap; }
String apSsid() { return apName; }
String ip() { return connected() ? WiFi.localIP().toString() : (ap ? WiFi.softAPIP().toString() : String("")); }
int rssi() { return connected() ? WiFi.RSSI() : -100; }

}  // namespace Net
