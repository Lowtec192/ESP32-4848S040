#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>

// Zeitstempel ungleich 0 ("gesetzt"). Nicht millis() | 1: das liegt bei geraden Werten 1 ms in der Zukunft,
// und millis() - Stempel läuft dann für einen Moment über.
inline uint32_t stampNow() {
  uint32_t t = millis();
  return t ? t : 1;
}

// Speicher im ioBroker-Adapter ("virtuelle SD-Karte", ab Firmware 0.19.0 und Adapter 0.5.0):
// Sicherung, Verläufe, Diashow, Ereignisprotokoll und Firmware-Updates. Alles läuft über die Verbindung, die
// der Adapter zum Panel aufbaut (WebSocket und HTTP) – das Panel öffnet selbst keine.
// Nachrichten: siehe Link.h
namespace Store {
  static const int PROTO = 1;                    // Feld "store" in der info-Nachricht

  bool message(const char *t, JsonDocument &d);  // Nachricht vom Adapter; true = verarbeitet
  void disconnected();                           // kein Adapter mehr verbunden
  void loop();

  bool active();                                 // Adapter mit Speicher ist verbunden
  void toJson(JsonObject o);                     // für /api/status

  // Sicherung
  bool backup();                                 // Adapter sichert Panels
  uint32_t lastBackup();                         // Unix-Zeit der letzten Sicherung, 0 = keine
  void changed();                                // Einstellungen oder Dateien geändert: bitte sichern
  void requestRestore(int id);                   // angebotene Sicherung übernehmen

  // Verläufe für Diagramme: kommen auf Anfrage und bleiben eine Weile im PSRAM
  bool history();
  bool series(const String &state, float hours, int n, std::vector<float> &out);

  // Diashow
  int slides();                                  // Anzahl Bilder im Adapter

  // Bild-Kacheln (GuiImage.cpp)
  bool images();                                 // Adapter kann Bilder liefern (ab 0.6.0)

  // Firmware
  bool firmware();                               // Adapter kümmert sich um die Suche nach Updates
  void requestCheck();
  void requestFirmware();
}
