#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Matrix-Regen („digitaler Regen“), synchron mit anderen Geräten über UDP.
// Protokoll: docs/matrix-sync.md (Version 1)
namespace Matrix {
  struct Params {
    uint32_t dur = 60;     // s, 0 = bis Stopp
    int spd = 100;         // 25..400 %
    int dens = 60;         // 1..100 %
    String col = "#00ff41";
    String txt;
  };
  Params defaults();                      // Vorgaben aus den Einstellungen

  void loop();                            // Netz, Wiederholungen, hello, Bildaufbau

  // Start/Stopp für alle (wird gesendet und hier genauso ausgeführt)
  void startAll(const Params &p);
  void stopAll(uint16_t fadeMs = 1000);
  // nur auf diesem Panel
  void startLocal(const Params &p);
  void stopLocal(uint16_t fadeMs = 600);

  // Bildschirmschoner-Art "matrix" bzw. "mxclock" (clock = Uhr aus Matrix-Zeichen):
  // forAll = auch die anderen Geräte starten (dort normaler Regen)
  void saverStart(bool forAll, bool clock = false);
  void saverEnd();
  bool saverRunning();

  bool running();                         // Regen wird angezeigt (oder wartet auf t0)
  void onFlush(int x1, int y1, int x2, int y2);   // LVGL hat diesen Bereich übermalt
  void statusJson(JsonObject o);          // Zustand und Teilnehmer für die Weboberfläche
}
