// Probebilder des Matrix-Regens am PC: g++ -O2 -I Wandpanel tools/matrix_preview.cpp -o /tmp/mxp && /tmp/mxp
#include <stdio.h>
#include <stdlib.h>
#include "MatrixCore.h"

static uint16_t fb[480 * 480];
static MxFrame fr;

static void save(const char *path) {
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6 480 480 255\n");
  for (int i = 0; i < 480 * 480; i++) {
    uint16_t p = fb[i];
    fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f);
  }
  fclose(f);
}

int main() {
  // Prüfwerte aus der Protokollbeschreibung
  printf("mx_hash(1,2,3,4)=%u (2399904952)  mx_hash(2864434397,31,1000,3)=%u (2757036628)\n", mx_hash(1, 2, 3, 4),
         mx_hash(2864434397u, 31, 1000, 3));
  MxRun m;
  m.seed = 2864434397u;
  m.dur = 60;
  mx_set_text(m, "WANDPANEL");
  fr.reset();
  long changed = 0, frames = 0;
  auto draw = [&](int c, int r, int g, int cr, int cg, int cb) {
    mx_draw_cell(fb + r * MX_CH * 480 + c * MX_CW, 480, g, cr, cg, cb);
    changed++;
  };
  for (int64_t t = 0; t <= 9000; t += 40) {
    mx_render(m, t, 256, 0, fr, draw);
    frames++;
    if (t == 3000) save("/tmp/mx_3s.ppm");
  }
  save("/tmp/mx_9s.ppm");
  printf("im Mittel %ld von %d Zellen je Bild neu \n", changed / frames, MX_W * MX_H);
  // Ende bei dur: nach Ablauf keine Tropfen mehr
  MxRun e = m; e.dur = 5;
  static uint8_t b[MX_W * MX_H], h[MX_W * MX_H];
  printf("sichtbar bei 4 s: %d, bei 12 s: %d (dur 5 s)\n", mx_compute(e, 4000, b, h), mx_compute(e, 12000, b, h));
}
