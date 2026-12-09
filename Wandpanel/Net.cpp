#include "Net.h"
#include "config.h"
#include "Settings.h"
#include "Gui.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <DNSServer.h>

namespace Net {

static DNSServer dns;
static bool ap = false;
static bool everConnected = false;
static bool wasConnected = false;
static bool mdnsUp = false;
static uint32_t staStart = 0, connectedSince = 0;
static String apName;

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
  bool c = WiFi.status() == WL_CONNECTED;
  if (c && !wasConnected) {
    everConnected = true;
    connectedSince = millis();
    Serial.printf("[wifi] verbunden, IP %s, RSSI %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    startMdns();
    if (!ap) Gui::showMain();
  }
  wasConnected = c;
  // Nach erfolgreicher Verbindung den AP noch kurz offen lassen, damit die Einrichtungsseite die neue IP anzeigen kann
  if (ap && c && millis() - connectedSince > 30000) {
    stopAp();
    Gui::showMain();
  }
  // Seit dem Start nie verbunden -> nach 20 s Einrichtungs-AP
  if (!ap && !everConnected && !c && millis() - staStart > 20000) startAp();
}

bool connected() { return WiFi.status() == WL_CONNECTED; }
bool apActive() { return ap; }
String apSsid() { return apName; }
String ip() { return connected() ? WiFi.localIP().toString() : (ap ? WiFi.softAPIP().toString() : String("")); }
int rssi() { return connected() ? WiFi.RSSI() : -100; }

}  // namespace Net
