#pragma once
#include <Arduino.h>
#include <vector>

// WLAN (Station, Einrichtungs-AP mit Captive Portal), mDNS, Uhrzeit
namespace Net {
  void begin();
  void loop();
  bool connected();
  bool apActive();
  String apSsid();
  String ip();
  int rssi();
  void reconnect();       // nach Änderung von SSID/Passwort/Hostname

  // WLAN-Suche ohne Blockieren (für das Schnellmenü am Panel)
  struct Found { String ssid; int rssi; bool open; };
  void scanStart();
  bool scanDone(std::vector<Found> &out);   // true, sobald Ergebnisse da sind

  // Neues Netz ausprobieren; nur bei Erfolg wird es gespeichert, sonst zurück zum alten
  void testConnect(const String &ssid, const String &pass);
  uint8_t testState();    // 0 = nichts, 1 = verbindet, 2 = erfolgreich, 3 = fehlgeschlagen
}
