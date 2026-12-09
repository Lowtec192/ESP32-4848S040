#pragma once
#include <Arduino.h>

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
}
