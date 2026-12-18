#pragma once
#include <Arduino.h>
#include <lvgl.h>

// Diashow im Bildschirmschoner: JPEG von der SD-Karte (Ordner /wandpanel/diashow) oder vom ioBroker-Adapter
namespace Slides {
  // source: "sd", "iobroker" oder "auto" (Karte, wenn dort Bilder liegen); false: keine Bilder
  bool start(uint32_t intervalS, bool shuffle, const char *source);
  void stop();
  void loop();                    // bestellt das nächste Bild beim Adapter
  const lv_image_dsc_t *poll();   // nächstes Bild, sobald fällig und fertig dekodiert, sonst nullptr
  bool active();
  int count();
  // Bild vom Adapter (im PSRAM); true = übernommen, sonst muss der Aufrufer den Speicher freigeben
  bool deliver(uint8_t *jpg, size_t len);
  void nothing();                 // Adapter hat gerade kein Bild
}
