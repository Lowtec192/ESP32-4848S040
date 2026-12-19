#pragma once
#include <Arduino.h>
#include <Arduino_GFX_Library.h>

// Hardwarezugriff: Display, Touch, Hintergrundbeleuchtung, Relais
namespace Board {
  extern Arduino_RGB_Display *gfx;

  bool begin();                         // Display + Touch + Backlight
  void setRotation(uint8_t r);          // 0..3
  void panelResync();                   // nach Flash-Schreibzugriffen aufrufen
  void setBacklight(uint8_t pct);       // 0..100 (Kennlinie und Grenzen aus den Einstellungen)
  uint8_t backlight();
  void backlightBegin();                // PWM (neu) einrichten, z. B. nach Änderung der Frequenz
  void backlightTest(float dutyPct, uint16_t freq = 0);   // Rohwert für die Kalibrierung, ca. 5 s

  bool touchOk();
  bool touchRead(int16_t &x, int16_t &y);   // true = gedrückt, Koordinaten bereits gedreht
  // alle Punkte der letzten Abfrage (GT911: bis zu 5), Koordinaten gedreht
  struct TouchInfo {
    uint8_t n = 0;            // Anzahl Punkte
    bool large = false;       // Chip meldet große Fläche (Bit 6 im Statusregister)
    uint16_t maxSize = 0;     // größte Kontaktfläche
    int16_t x[5], y[5];
    uint16_t size[5];
  };
  const TouchInfo &touchInfo();

  void buzzerBegin();                   // nach Änderung der Einstellung erneut aufrufen
  void beep(uint16_t freq, uint16_t ms);
  void loop();                          // beendet Töne

  void relaysBegin();
  void relaySet(uint8_t i, bool on);    // i = 0..RELAY_COUNT-1
  bool relayGet(uint8_t i);

  // Bildschirminhalt als 16-Bit-BMP (so gedreht wie angezeigt)
  size_t screenshotSize();
  void screenshotWrite(Print &out);
  // fürs Wischen (Snap.cpp), logische Koordinaten, volle Breite: Zeilen lesen; zwei Seitenbilder nebeneinander ausgeben
  void readRows(int y0, int h, uint16_t *out);
  // Seitenbilder direkt anzeigen: a um off Pixel nach links verschoben, rechts daneben b, ab Zeile y0 bis unten. Der
  // Bildspeicher bleibt unberührt. false = bei dieser Drehung nicht möglich, dann drawPair()
  bool slide(const uint16_t *a, const uint16_t *b, int off, int y0, uint16_t empty);
  void slideEnd();                      // wieder den Bildspeicher anzeigen; wartet, bis die Bilder frei sind
  uint32_t slideFrames();               // so oft stand eine neue Verschiebung auf dem Bildschirm
  void drawPair(const uint16_t *a, const uint16_t *b, int off, int y0, int h, uint16_t empty, uint16_t *strip, int stripH);
  void screenBlock(int bx, int by, int blk, uint16_t *out);   // Bildausschnitt für die Live-Ansicht
}
