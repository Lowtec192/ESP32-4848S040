#pragma once
#include <Arduino.h>
#include <FS.h>
#include <ArduinoJson.h>

// microSD-Karte im Steckplatz des Panels (SPI, FAT32/exFAT)
namespace Sd {
  void begin();                 // nach Board::begin(): die Display-Initialisierung braucht SCK/MOSI zuerst
  void loop();                  // versucht ohne Karte gelegentlich neu einzubinden (nur bei dunklem Bildschirm)
  bool mounted();
  bool remount();               // Karte neu einbinden (z. B. nach dem Einstecken)
  void lost();                  // nach einem Lese-/Schreibfehler: Karte als entfernt behandeln
  fs::FS &fs();
  uint64_t total();
  uint64_t used();
  void toJson(JsonObject o);

  // Hilfen für beide Dateisysteme
  bool mkdirs(fs::FS &f, const String &dir);            // legt alle Ebenen an
  bool copyFile(fs::FS &src, const String &from, fs::FS &dst, const String &to);
  bool removeTree(fs::FS &f, const String &path);       // Datei oder Ordner samt Inhalt
}

// Ereignisprotokoll: die letzten Einträge im RAM, alle Einträge zusätzlich auf der SD-Karte
namespace Events {
  void add(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
  void toJson(JsonArray a);     // neueste zuletzt
  bool pending(JsonArray a, int max);   // für den Adapter: noch nicht gemeldete Einträge {"t":ms,"m":Text}; false = keine
}
