#pragma once
// Fertige Seitenbilder fürs Wischen (RGB565, Fläche unter der Kopfzeile, samt Hintergrund). Eine Seite neu zu zeichnen
// dauert auf dem Panda Touch über 100 ms, ein Seitenbild zu verschieben nur einen Bruchteil davon. Die Nachbarseiten
// werden im Leerlauf streifenweise vorbereitet, die aktuelle Seite kommt beim Wischen aus dem Bildspeicher.
#include "config.h"
#include <lvgl.h>

namespace Snap {
  static const int HDR = 48, H = SCREEN_H - HDR;

  void begin(uint16_t *stripBuf, int stripLines);   // Zeichenpuffer von LVGL, zwischen zwei Bildern frei
  void reset();                        // Oberfläche neu aufgebaut oder Hintergrund getauscht: nichts gilt mehr
  void release();                      // Speicher hergeben (Diashow, Bilder dekodieren, Matrix-Regen)
  void dirty(int page);                // Inhalt einer Seite hat sich geändert
  bool ready(int page);                // Bild vorhanden (kann kurz veraltet sein)
  bool stale(int page);                // … aber der Inhalt hat sich seitdem geändert
  bool renderNow(int page, int cur);   // sofort ganz zeichnen
  bool capture(int page, int keep);    // aus dem Bildspeicher übernehmen; das Bild der Seite keep bleibt
  void idle(int cur, int count, int dir);   // einen Streifen einer Nachbarseite zeichnen, zuerst in Wischrichtung
  void compose(int left, int right, int off);   // links die Seite left, um off Pixel hinausgeschoben, daneben right (-1 = leer)
  void finish(int page);               // Wischen zu Ende: Seite page (-1 = keine) in den Bildspeicher, Seitenbilder sind frei
  int count();                         // belegte Seitenbilder
}
