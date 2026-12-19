#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <lvgl.h>

// Zufälliges Hintergrundbild von picsum.photos, vom Panel selbst geladen.
// Ein eigener Task lädt das JPEG (Bildschirmgröße) per HTTPS, dekodiert es in einen zweiten Puffer und
// legt es zusätzlich im internen Speicher ab (/picsum.jpg), damit nach einem Neustart sofort
// wieder dasselbe Bild da ist – auch ohne Internet.
namespace Picsum {
  void begin();
  void loop();                          // aus der Hauptschleife: Bild tauschen, wenn ein neues fertig ist
  const lv_image_dsc_t *image();        // aktuelles Bild oder nullptr
  void next();                          // sofort ein neues Bild holen
  bool saveToSd(String &file, String &err);   // aktuelles JPEG in den Diashow-Ordner der SD-Karte
  bool currentJpeg(const uint8_t *&data, size_t &len);
  void settingsChanged();               // nach Änderung von pxOn/pxBlur/pxGray/pxDark/pxChange
  void statusJson(JsonObject o);
  bool decoding();                      // braucht gerade viel PSRAM, die Seitenbilder (Snap.h) bleiben so lange weg
}
