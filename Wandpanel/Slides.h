#pragma once
#include <Arduino.h>
#include <lvgl.h>

// Diashow im Bildschirmschoner (JPEG von der SD-Karte, Ordner /wandpanel/diashow)
namespace Slides {
  bool start(uint32_t intervalS, bool shuffle);   // false: keine Karte oder keine Bilder
  void stop();
  const lv_image_dsc_t *poll();   // nächstes Bild, sobald fällig und fertig dekodiert, sonst nullptr
  bool active();
  int count();
}
