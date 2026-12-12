// Probebilder des Matrix-Regens am PC:
//   g++ -O2 -I Wandpanel tools/matrix_preview.cpp -o /tmp/mxp && /tmp/mxp [Überlagerung.rgba]
// schreibt /tmp/mx_<größe>.ppm (normaler Regen) und /tmp/mx_uhr_<größe>.ppm (Uhr aus Matrix-Zeichen).
// Die optionale Überlagerung ist ein 480x480 ARGB-Bild (Byte-Reihenfolge R,G,B,A) für Datum/Wert;
// verwendet werden die Zeilen 292..391 (wie auf dem Panel).
#include <stdio.h>
#include <stdlib.h>
#include "MatrixCore.h"

static uint16_t fb[480 * 480];
static uint8_t mask[480 * 480];
static uint32_t ovl[480 * 480];
static MxFrame fr;
static uint8_t frBright[MX_MAXCELLS], frHead[MX_MAXCELLS];
static uint32_t frKey[MX_MAXCELLS];

static void save(const char *path) {
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6 480 480 255\n");
  for (int i = 0; i < 480 * 480; i++) {
    uint16_t p = fb[i];
    fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f);
  }
  fclose(f);
}

int main(int argc, char **argv) {
  // Prüfwerte aus der Protokollbeschreibung
  printf("mx_hash(1,2,3,4)=%u (2399904952)  mx_hash(2864434397,31,1000,3)=%u (2757036628)\n", mx_hash(1, 2, 3, 4),
         mx_hash(2864434397u, 31, 1000, 3));
  bool haveOvl = false;
  if (argc > 1) {
    FILE *f = fopen(argv[1], "rb");
    if (f) {
      for (int i = 0; i < 480 * 480; i++) {
        uint8_t q[4];
        if (fread(q, 1, 4, f) != 4) break;
        ovl[i] = ((uint32_t)q[3] << 24) | (q[0] << 16) | (q[1] << 8) | q[2];
      }
      fclose(f);
      haveOvl = true;
    }
  }
  mx_clock_mask(mask, "15:08", 178);
  for (int gi = 0; gi < 3; gi++) {
    const MxGrid &g = MX_GRIDS[gi];
    for (int clock = 0; clock < 2; clock++) {
      MxRun m;
      m.seed = 2864434397u;
      m.grid = &g;
      m.dur = clock ? 0 : 60;
      m.dens = clock ? 45 : 60;
      m.field = clock;
      mx_set_text(m, clock ? "" : "WANDPANEL");
      fr.bright = frBright; fr.head = frHead; fr.key = frKey; fr.n = MX_MAXCELLS;
      fr.reset();
      memset(fb, 0, sizeof(fb));
      long changed = 0, frames = 0;
      auto draw = [&](int c, int r, int gl, int cr, int cg, int cb, int bright, bool head) {
        uint16_t *o = fb + r * g.ch * 480 + c * g.cw;
        if (clock) {
          const uint32_t *ov = haveOvl ? ovl + 292 * 480 : nullptr;
          uint8_t kind = mx_clock_kind(g, c, r, mask, ov, 292, 100);
          if (kind == 2) {
            mx_draw_cell_clock(m, o, 480, c * g.cw, r * g.ch, gl, bright, head, 256, mask, ov, 292, 100);
          } else {
            uint16_t lut[16];
            mx_clock_lut(m, bright, head, 256, kind == 1, lut);
            mx_draw_cell_lut(g, o, 480, gl, lut);
          }
        } else {
          mx_draw_cell(g, o, 480, gl, cr, cg, cb);
        }
        changed++;
      };
      for (int64_t t = 0; t <= 9000; t += 40) {
        mx_render(m, t, 256, 0, fr, draw);
        frames++;
      }
      char path[64];
      snprintf(path, sizeof(path), clock ? "/tmp/mx_uhr_%dx%d.ppm" : "/tmp/mx_%dx%d.ppm", g.cw, g.ch);
      save(path);
      printf("%s: im Mittel %ld von %d Zellen je Bild neu\n", path, changed / frames, g.cols * g.rows);
    }
  }
  // Ende bei dur: nach Ablauf keine Tropfen mehr
  MxRun e;
  e.seed = 2864434397u;
  e.dur = 5;
  static uint8_t b[MX_MAXCELLS], h[MX_MAXCELLS];
  printf("sichtbar bei 4 s: %d, bei 12 s: %d (dur 5 s)\n", mx_compute(e, 4000, b, h), mx_compute(e, 12000, b, h));
}
