#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Startanimation (layout.boot): {"mode":"matrix"|"logo"|"image"|"off","text":..,"icon":..}
// Ohne Angabe: Matrix-Regen mit dem Namen des Panels.
// Ablauf: still() zeichnet gleich nach dem Einschalten ein ruhiges Standbild, begin() startet die Animation
// über der fertigen Oberfläche. Sie endet, sobald der Adapter die Werte geschickt hat, spätestens nach MAX_MS.
namespace Boot {
  bool still(bool crashed);       // direkt nach Board::begin(); false = Startschritte als Text zeigen
  void remember();                // Standbild für den nächsten Start merken (nach Layout-Änderung)
  void begin();                   // am Ende von setup()
  void loop();
  bool active();
  void skip();                    // Antippen: gleich überblenden
  void abort();                   // sofort weg (Update, Matrix-Regen von anderen Geräten)
  bool test(JsonObjectConst cfg); // aus dem Designer: einmal abspielen
  bool capture(int x1, int y1, int x2, int y2, const uint16_t *px);   // LVGL-Ausgabe abfangen (true = nicht anzeigen)
  bool validImage(const String &path);
}
