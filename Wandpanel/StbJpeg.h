#pragma once
#include <Arduino.h>

// JPEG-Dekodierung mit stb_image, auch progressiv (StbJpeg.cpp). Das Bild kommt zeilenweise und wird dabei auf
// Bildschirmgröße skaliert – ein Zwischenpuffer für das ganze RGB-Bild entfällt.
//
// Speicherbedarf (PSRAM): progressiv 4:2:0 rund 4,5 Byte je Bildpunkt, also 1,7 MB bei 800 x 480.
// Der Zielpuffer wird erst geholt, wenn davon zwei Drittel schon wieder frei sind.
namespace StbJpeg {
  struct Target {
    // liefert den Zielpuffer (SCREEN_W x SCREEN_H, RGB565), sobald das Bild entpackt ist; nullptr = kein Speicher
    uint16_t *(*buffer)(void *ctx);
    void *ctx;
    uint32_t mul = 256;                  // Helligkeit, 256 = unverändert
    volatile bool *stop = nullptr;       // vorzeitig abbrechen
  };
  // mittiger Ausschnitt im Seitenverhältnis des Displays; false: *err nennt den Grund (auf Deutsch)
  bool decode(const uint8_t *data, size_t len, const Target &t, int *w, int *h, String &err);
  bool info(const uint8_t *data, size_t len, int *w, int *h);
}
