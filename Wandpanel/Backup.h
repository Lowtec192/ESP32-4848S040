#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Sicherung auf der SD-Karte: /wandpanel/sicherung/<name>/
//   info.json       Firmware, Gerät, Datum
//   settings.json   alle Einstellungen inkl. Passwörter (die Karte also sicher aufbewahren)
//   daten/          kompletter Inhalt des internen Speichers (Layout, Bilder, Icons)
namespace Backup {
  bool create(const String &name, String &err);          // name leer = Datum/Uhrzeit
  void list(JsonArray a);                                // neueste zuerst
  struct Options { bool settings = true, wifi = true, identity = true, files = true; };
  bool restore(const String &name, const Options &o, String &err);   // danach Neustart nötig
  bool remove(const String &name);
  String newest();                                       // jüngste Sicherung oder ""
  bool readInfo(const String &name, JsonDocument &info);

  void scheduleAuto();      // nach Änderungen: automatische Sicherung in einigen Sekunden
  void loop();

  bool applyWifiTxt();      // /wifi.txt auf der Karte übernehmen (vor Net::begin aufrufen)
}
