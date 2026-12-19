#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// PINs der Alarm-Kacheln. Im Layout steht je Zustand nur ein Verweis (alarmModes[].pin), die PIN selbst liegt im NVS:
//   "="  Standard-PIN aus den Einstellungen    "-"  keine PIN    sonst  Kennung einer eigenen PIN
// Fehlversuche zählen je PIN. Sonst könnte jemand, der nur die PIN zum Scharfschalten kennt, damit den Zähler
// zurücksetzen und die zum Unscharfschalten in Ruhe durchprobieren.
namespace AlarmPins {
  enum Rule : uint8_t { FREE, NEEDED, MISSING };   // MISSING: Verweis ohne PIN (Layout von einem anderen Panel) -> gesperrt
  Rule rule(const String &ref);
  String check(const String &ref, const String &in, const String &what);   // "" = richtig, sonst Meldung
  void resetFails(const String &ref);
  bool merge(JsonObjectConst pins, String &err);   // neue eigene PINs: Kennung -> Ziffern
  void ids(JsonArray out);                         // vorhandene Kennungen, ohne PIN
  void prune();                                    // nicht mehr verwendete löschen (nach dem Speichern des Layouts)
}
