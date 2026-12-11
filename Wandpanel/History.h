#pragma once
#include <Arduino.h>
#include <vector>

// Feine Aufzeichnung für Diagramme auf der SD-Karte: ein Wert je 5 Minuten (Mittelwert),
// 30 Tage als Ringdatei je Datenpunkt unter /wandpanel/verlauf/<hash>.r5
namespace History {
  static const uint32_t SLOT_S = 300;           // 5 Minuten
  static const uint32_t SLOTS = 30 * 24 * 12;   // 30 Tage

  bool sample(const String &state, double v);   // jede Sekunde je Datenpunkt; true = Slot geschrieben
  bool available(const String &state);          // Karte, Uhrzeit und Datei vorhanden
  // Mittelwerte für die letzten `hours` Stunden in n Abschnitten (NAN = keine Daten).
  // Liefert false, wenn keine feinen Daten verfügbar sind.
  bool series(const String &state, float hours, int n, std::vector<float> &out);
}
