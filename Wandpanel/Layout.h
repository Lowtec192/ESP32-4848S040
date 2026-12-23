#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>

// Seiten-Layout (Kacheln im Raster), gespeichert als /layout.json im FFat
namespace Layout {
  bool begin();                       // Dateisystem + Layout laden (sonst Vorgabe)
  JsonDocument &doc();
  String json();                      // aktuelles Layout als Text
  bool set(const String &json, String &err);   // prüfen, speichern, übernehmen
  bool commit(String &err);           // geänderten doc() speichern (Revision zählt hoch)
  void resetToDefault();
  uint32_t revision();                // zählt bei jeder Änderung hoch
  bool isAlarmCommand(const String &id);
  std::vector<String> ids();          // alle verwendeten ioBroker-IDs (ohne relay:)
  bool customized();                  // eigenes Layout gespeichert (nicht die Vorgabe)
  bool fsOk();
  size_t fsUsed();
  size_t fsTotal();
}
