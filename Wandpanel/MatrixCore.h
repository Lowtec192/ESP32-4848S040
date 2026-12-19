#pragma once
// Rechenkern für den Matrix-Regen nach docs/matrix-sync.md (Version 1).
// Reines C++ ohne Arduino-Abhängigkeiten, damit er sich auch am PC prüfen lässt
// (tools/matrix_preview.cpp erzeugt daraus Probebilder).
#include <stdint.h>
#include <string.h>
#include "MatrixGlyphs.h"

// Bildschirmgröße (am PC ohne config.h: 480 x 480)
#ifndef SCREEN_W
#define SCREEN_W 480
#define SCREEN_H 480
#endif

static inline uint32_t mx_mix(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352dU;
  x ^= x >> 15; x *= 0x846ca68bU;
  x ^= x >> 16; return x;
}
static inline uint32_t mx_hash(uint32_t seed, uint32_t c, uint32_t n, uint32_t j) {
  uint32_t h = mx_mix(seed ^ 0x9E3779B9U);
  h = mx_mix(h ^ c);
  h = mx_mix(h ^ n);
  return mx_mix(h ^ j);
}

// ---------------- Raster (Zeichengröße) ----------------
struct MxGrid {
  uint8_t cw, ch, cols, rows;   // Zellgröße in Pixeln, Anzahl Spalten/Zeilen auf dem Bildschirm
  const uint8_t *glyphs;        // MX_GLYPHS Zeichen, je cw*ch/2 Byte
  uint16_t bytes;
};
inline const MxGrid MX_GRIDS[3] = {
  {16, 20, SCREEN_W / 16, SCREEN_H / 20, &MX_GLYPH_16x20[0][0], 160},   // groß
  {12, 15, SCREEN_W / 12, SCREEN_H / 15, &MX_GLYPH_12x15[0][0], 90},    // mittel
  {10, 12, SCREEN_W / 10, SCREEN_H / 12, &MX_GLYPH_10x12[0][0], 60},    // klein
};
static const int MX_MAXW = SCREEN_W / 10, MX_MAXH = SCREEN_H / 12, MX_MAXCELLS = MX_MAXW * MX_MAXH, MX_MAXCH = 20;
static const int MX_P = 400;                 // Fensterlänge in ms

struct MxRun {
  uint32_t seed = 0;
  int spd = 100, dens = 60;   // spd wie gesendet (25..400 %)
  uint32_t dur = 0;           // s, 0 = endlos
  uint8_t r = 0x00, g = 0xff, b = 0x41;
  uint16_t text[48];          // Glyphen-Index je Zeichen (255 = Leerzeichen)
  int textLen = 0;
  const MxGrid *grid = &MX_GRIDS[0];
  bool field = false;         // jede Zelle trägt ein Zeichen (Grundhelligkeit), für die Uhr-Form
};

static inline const uint8_t *mx_glyph_bits(const MxGrid &g, int idx) { return g.glyphs + idx * g.bytes; }

// Tempo in Zeilen je Sekunde so umrechnen, dass der Regen in Pixeln gleich schnell bleibt
static inline int mx_speed(const MxRun &m) { return m.spd * 20 / m.grid->ch; }

// Helligkeit (0..255) und Kopf je Zelle zur Durchlaufzeit t (ms).
// Liefert die Anzahl sichtbarer Tropfen (0 nach Ablauf von dur = Durchlauf beendet).
static inline int mx_compute(const MxRun &m, int64_t t, uint8_t *bright, uint8_t *head) {
  const int W = m.grid->cols, H = m.grid->rows;
  memset(bright, 0, W * H);
  memset(head, 0, W * H);
  if (t < 0) return 1;
  int spd = mx_speed(m);
  int64_t vmin = 600LL * spd / 100;
  int64_t tmax = (int64_t)(H + 16) * 100000 / (vmin > 0 ? vmin : 1);
  int64_t nTo = t / MX_P, nFrom = (t - tmax) / MX_P;
  if (nFrom < 0) nFrom = 0;
  int visible = 0;
  for (int c = 0; c < W; c++) {
    for (int64_t n = nFrom; n <= nTo; n++) {
      uint32_t nn = (uint32_t)n;
      if ((int)(mx_hash(m.seed, c, nn, 0) % 100) >= m.dens) continue;
      int64_t s = n * MX_P + mx_hash(m.seed, c, nn, 1) % MX_P;
      if (m.dur && s >= (int64_t)m.dur * 1000) continue;
      if (s > t) continue;
      // (t - s) ist hier kleiner als tmax (höchstens ~75 s), passt mit v also in 32 Bit (keine 64-Bit-Division)
      int32_t v = (int32_t)((600 + mx_hash(m.seed, c, nn, 2) % 1000) * (uint32_t)spd / 100);
      int L = 4 + mx_hash(m.seed, c, nn, 3) % 12;
      int32_t y = (int32_t)((uint32_t)(t - s) * (uint32_t)v / 100000u);
      if (y - L >= H) continue;
      visible++;
      for (int k = 0; k < L; k++) {
        int32_t row = y - k;
        if (row < 0 || row >= H) continue;
        int i = (int)row * W + c;
        uint8_t b = (uint8_t)(255 * (L - k) / L);
        if (b > bright[i]) bright[i] = b;
        if (k == 0) head[i] = 1;
      }
    }
  }
  return visible;
}

// Zeichen einer Zelle: wechselt je Zelle alle 0,6–2 s, im Kopf schneller (nicht synchron nötig)
static inline int mx_glyph(const MxRun &m, int64_t t, int c, int r, bool isHead) {
  uint32_t per = isHead ? 90 : 600 + mx_hash(m.seed ^ 0x51ED, c, r, 7) % 1400;
  uint32_t slot = (uint32_t)(t > 0 ? t : 0) / per;   // 32 Bit reicht (Durchlauf < 49 Tage)
  return mx_hash(m.seed ^ 0xA5A5, c, r, slot) % MX_RAIN_GLYPHS;
}

// Grundhelligkeit einer Zelle im dichten Zeichenfeld (36..82 von 255)
static inline uint8_t mx_field_base(const MxRun &m, int c, int r) {
  return 36 + mx_hash(m.seed ^ 0xF1E1D, c, r, 9) % 47;
}

static inline uint16_t mx_rgb565(int r, int g, int b) {
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  if (r < 0) r = 0;
  if (g < 0) g = 0;
  if (b < 0) b = 0;
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Eine Zelle in einen RGB565-Puffer zeichnen, Hintergrund schwarz.
// out zeigt auf die linke obere Ecke der Zelle, stride = Pixel je Pufferzeile.
static inline void mx_draw_cell(const MxGrid &gr, uint16_t *out, int stride, int glyph, int fr, int fg, int fb_) {
  uint16_t lut[16];
  for (int a = 0; a < 16; a++) lut[a] = mx_rgb565(fr * a / 15, fg * a / 15, fb_ * a / 15);
  const uint8_t *g = glyph >= 0 ? mx_glyph_bits(gr, glyph) : nullptr;
  for (int y = 0; y < gr.ch; y++, out += stride)
    for (int x = 0; x < gr.cw; x += 2) {
      uint8_t p = g ? g[(y * gr.cw + x) >> 1] : 0;
      out[x] = lut[p >> 4];
      out[x + 1] = lut[p & 15];
    }
}

// Farbe einer Zelle aus Helligkeit, Kopf und Gesamtverstärkung (gain 0..256, 256 = normal).
// Der Kopf geht Richtung Weiß, der Schweif bleibt in der Grundfarbe und wird quadratisch dunkler.
static inline int mx_d255(int x) { return (x + 1 + (x >> 8)) >> 8; }   // x / 255 für 0..65535, ohne Division

static inline void mx_cell_color(const MxRun &m, uint8_t bright, bool isHead, int gain, int glow, int &r, int &g, int &b) {
  if (isHead) {
    int w = 170 + glow;   // Anteil Weiß
    if (w > 255) w = 255;
    r = mx_d255(m.r * (255 - w) + 255 * w);
    g = mx_d255(m.g * (255 - w) + 255 * w);
    b = mx_d255(m.b * (255 - w) + 255 * w);
  } else {
    int k = mx_d255(bright * bright);   // Verlauf zum Ende hin dunkler
    if (k < 18) k = bright ? 18 : 0;
    r = mx_d255(m.r * k);
    g = mx_d255(m.g * k);
    b = mx_d255(m.b * k);
  }
  r = r * gain >> 8;
  g = g * gain >> 8;
  b = b * gain >> 8;
}

// ---------------- Uhr aus Matrix-Zeichen ----------------
// Zelle (linke obere Ecke x0, y0 auf dem Bildschirm) mit Form und Überlagerung zeichnen.
// mask: Bildschirmgröße, 0..255 je Pixel (Form der Uhrzeit). ovl: ARGB8888-Streifen (volle Breite,
// ovH Zeilen ab Bildschirmzeile ovY) für Datum und Wert, nullptr = keiner.
// Außerhalb der Form ist der Regen gedämpft, in der Form stehen die Zeichen hell und weißgrün,
// der Regen lässt sie aufleuchten. bright: 0..255 (Regen bzw. Grundhelligkeit), gain 0..256.
static const int MX_OUTSIDE = 56;    // Helligkeit außen (von 256)

// Kennwerte einer Zelle (aus Helligkeit und Kopf)
struct MxClockCell { int lumOut, lumIn, wOut, wIn; };
static inline MxClockCell mx_clock_cell(int bright, bool head) {
  MxClockCell k;
  k.lumOut = bright * MX_OUTSIDE >> 8;               // außen
  k.lumIn = 217 + (38 * bright) / 255;               // innen: 0,85 + 0,15 * L
  k.wOut = head ? 96 : 0;                            // Weißanteil außen (Kopf)
  k.wIn = 89 + (head ? 153 : 0) + bright * 51 / 255; // 0,35 + 0,6 * Kopf + 0,2 * L
  if (k.wIn > 255) k.wIn = 255;
  return k;
}

// Farbtabelle (16 Deckungsstufen) für Zellen ganz außerhalb bzw. ganz innerhalb der Form
static inline void mx_clock_lut(const MxRun &m, int bright, bool head, int gain, bool inside, uint16_t lut[16]) {
  MxClockCell k = mx_clock_cell(bright, head);
  int w = inside ? k.wIn : k.wOut;
  int cr = mx_d255(m.r * (255 - w) + 255 * w), cg = mx_d255(m.g * (255 - w) + 255 * w),
      cb = mx_d255(m.b * (255 - w) + 255 * w);
  for (int q = 0; q < 16; q++) {
    int a = q * 17;
    int lum = inside ? mx_d255(a * k.lumIn) + 15 : mx_d255(a * k.lumOut);
    if (lum > 255) lum = 255;
    lum = lum * gain >> 8;
    lut[q] = mx_rgb565(mx_d255(cr * lum), mx_d255(cg * lum), mx_d255(cb * lum));
  }
}

// Zelle mit fertiger Farbtabelle zeichnen (glyph < 0: nur lut[0])
static inline void mx_draw_cell_lut(const MxGrid &gr, uint16_t *out, int stride, int glyph, const uint16_t lut[16]) {
  const uint8_t *g = glyph >= 0 ? mx_glyph_bits(gr, glyph) : nullptr;
  for (int y = 0; y < gr.ch; y++, out += stride)
    for (int x = 0; x < gr.cw; x += 2) {
      uint8_t p = g ? g[(y * gr.cw + x) >> 1] : 0;
      out[x] = lut[p >> 4];
      out[x + 1] = lut[p & 15];
    }
}

// Farben (R, G, B je 16 Deckungsstufen) für außen bzw. innen
static inline void mx_clock_rgb(const MxRun &m, const MxClockCell &k, int gain, bool inside, uint8_t out[16][3]) {
  int w = inside ? k.wIn : k.wOut;
  int cr = mx_d255(m.r * (255 - w) + 255 * w), cg = mx_d255(m.g * (255 - w) + 255 * w),
      cb = mx_d255(m.b * (255 - w) + 255 * w);
  for (int q = 0; q < 16; q++) {
    int a = q * 17;
    int lum = inside ? mx_d255(a * k.lumIn) + 15 : mx_d255(a * k.lumOut);
    if (lum > 255) lum = 255;
    lum = lum * gain >> 8;
    out[q][0] = mx_d255(cr * lum);
    out[q][1] = mx_d255(cg * lum);
    out[q][2] = mx_d255(cb * lum);
  }
}

// Zelle (linke obere Ecke x0, y0 auf dem Bildschirm) Pixel für Pixel mit Form und Überlagerung
// zeichnen – nur für Zellen am Rand der Form oder im Streifen mit Datum/Wert.
// mask: Bildschirmgröße, 0..255 je Pixel (Form der Uhrzeit). ovl: ARGB8888-Streifen (volle Breite,
// ovH Zeilen ab Bildschirmzeile ovY), nullptr = keiner. Je Pixel wird zwischen der Farbe außen
// und innen nach der Form gemischt, darüber kommt der Streifen.
static inline void mx_draw_cell_clock(const MxRun &m, uint16_t *out, int stride, int x0, int y0, int glyph, int bright,
                                      bool head, int gain, const uint8_t *mask, const uint32_t *ovl, int ovY, int ovH) {
  const MxGrid &gr = *m.grid;
  const uint8_t *g = glyph >= 0 ? mx_glyph_bits(gr, glyph) : nullptr;
  MxClockCell k = mx_clock_cell(bright, head);
  uint8_t co[16][3], ci[16][3];
  mx_clock_rgb(m, k, gain, false, co);
  mx_clock_rgb(m, k, gain, true, ci);
  for (int y = 0; y < gr.ch; y++, out += stride) {
    int yy = y0 + y;
    const uint8_t *mrow = mask + yy * SCREEN_W + x0;
    const uint32_t *orow = (ovl && yy >= ovY && yy < ovY + ovH) ? ovl + (yy - ovY) * SCREEN_W + x0 : nullptr;
    const uint8_t *grow = g ? g + ((y * gr.cw) >> 1) : nullptr;
    for (int x = 0; x < gr.cw; x++) {
      int q = 0;
      if (grow) q = (x & 1) ? (grow[x >> 1] & 15) : (grow[x >> 1] >> 4);
      int mk = mrow[x], im = 255 - mk;
      int r = (co[q][0] * im + ci[q][0] * mk) >> 8;
      int gg = (co[q][1] * im + ci[q][1] * mk) >> 8;
      int b = (co[q][2] * im + ci[q][2] * mk) >> 8;
      if (orow) {
        uint32_t o = orow[x];
        int oa = o >> 24;
        if (oa) {
          int ia = 255 - oa;
          r = (r * ia + ((o >> 16) & 255) * oa) >> 8;
          gg = (gg * ia + ((o >> 8) & 255) * oa) >> 8;
          b = (b * ia + (o & 255) * oa) >> 8;
        }
      }
      out[x] = (uint16_t)(((r >> 3) << 11) | ((gg >> 2) << 5) | (b >> 3));
    }
  }
}

// Zellart für die Uhr bestimmen: 0 = ganz außen, 1 = ganz innen, 2 = Rand oder Streifen (Pixel für Pixel)
static inline uint8_t mx_clock_kind(const MxGrid &gr, int c, int r, const uint8_t *mask, const uint32_t *ovl, int ovY,
                                    int ovH) {
  int mn = 255, mx = 0, x0 = c * gr.cw, y0 = r * gr.ch;
  bool ov = false;
  for (int y = 0; y < gr.ch; y++) {
    int yy = y0 + y;
    const uint8_t *mrow = mask + yy * SCREEN_W + x0;
    for (int x = 0; x < gr.cw; x++) {
      if (mrow[x] < mn) mn = mrow[x];
      if (mrow[x] > mx) mx = mrow[x];
    }
    if (ovl && yy >= ovY && yy < ovY + ovH) {
      const uint32_t *orow = ovl + (yy - ovY) * SCREEN_W + x0;
      for (int x = 0; x < gr.cw; x++)
        if (orow[x] >> 24) ov = true;
    }
  }
  if (ov || (mx > 0 && mn < 255)) return 2;
  return mx ? 1 : 0;
}

// Form der Uhrzeit (z. B. "15:08") mittig bei Höhe cy in die Maske schreiben
static inline void mx_clock_mask(uint8_t *mask, const char *hm, int cy) {
  memset(mask, 0, SCREEN_W * SCREEN_H);
  int w = 0;
  for (const char *p = hm; *p; p++)
    for (const auto &d : MX_CLOCK)
      if (d.c == *p) w += d.w;
  int x0 = (SCREEN_W - w) / 2, y0 = cy - MX_CLOCK_H / 2;
  for (const char *p = hm; *p; p++)
    for (const auto &d : MX_CLOCK) {
      if (d.c != *p) continue;
      int rowBytes = (d.w + 1) / 2;
      for (int y = 0; y < MX_CLOCK_H; y++) {
        int yy = y0 + y;
        if (yy < 0 || yy >= SCREEN_H) continue;
        for (int x = 0; x < d.w; x++) {
          int xx = x0 + x;
          if (xx < 0 || xx >= SCREEN_W) continue;
          uint8_t q = d.bits[y * rowBytes + (x >> 1)];
          mask[yy * SCREEN_W + xx] = ((x & 1) ? (q & 15) : (q >> 4)) * 17;
        }
      }
      x0 += d.w;
    }
}

// ---------------- Bildaufbau ----------------
// Zustand zwischen zwei Bildern: was zuletzt in jeder Zelle stand (nur Änderungen zeichnen)
// und welche Zeichen des Texts schon „aufgedeckt“ wurden.
struct MxFrame {
  uint8_t *bright = nullptr;   // je Zelle (cols * rows), Speicher stellt der Aufrufer bereit
  uint8_t *head = nullptr;
  uint32_t *key = nullptr;
  int n = 0;
  uint8_t lit[MX_MAXW];
  void reset() {
    if (key) memset(key, 0xff, n * sizeof(uint32_t));
    memset(lit, 0, sizeof(lit));
  }
};

// Ein Bild rechnen; für jede geänderte Zelle wird draw(c, r, glyph, r8, g8, b8, bright, head)
// aufgerufen (glyph < 0 = leer). gain: Gesamthelligkeit 0..256 (Takt, Ausblenden),
// glow: zusätzliches Leuchten am Kopf (Taktschlag). Liefert die Anzahl sichtbarer Tropfen.
template <typename Draw>
static inline int mx_render(const MxRun &m, int64_t t, int gain, int glow, MxFrame &f, Draw draw) {
  const int W = m.grid->cols, H = m.grid->rows;
  int visible = mx_compute(m, t, f.bright, f.head);
  int textRow = H / 2;
  int tl = m.textLen > W ? W : m.textLen;
  int tc0 = (W - tl) / 2;
  for (int r = 0; r < H; r++) {
    for (int c = 0; c < W; c++) {
      int i = r * W + c;
      uint8_t b = f.bright[i];
      bool hd = f.head[i];
      if (m.field) {   // dichtes Feld: jede Zelle hat ein Zeichen mit Grundhelligkeit
        uint8_t base = mx_field_base(m, c, r);
        if (b < base) b = base;
      }
      int glyph = -1, cr = 0, cg = 0, cb = 0;
      bool isText = r == textRow && c >= tc0 && c < tc0 + tl && m.text[c - tc0] != 255;
      if (isText) {
        uint8_t &lit = f.lit[c - tc0];
        if (hd) lit = 1;                   // ein Kopf deckt das Zeichen auf, es bleibt dann stehen
        if (lit) {
          glyph = m.text[c - tc0];
          int w = 140;                     // Text heller und weißlicher als der Regen
          cr = (m.r * (255 - w) + 255 * w) / 255;
          cg = (m.g * (255 - w) + 255 * w) / 255;
          cb = (m.b * (255 - w) + 255 * w) / 255;
          cr = cr * gain / 256; cg = cg * gain / 256; cb = cb * gain / 256;
          b = 255;
        }
      }
      if (glyph < 0 && b) {
        glyph = mx_glyph(m, t, c, r, hd);
        mx_cell_color(m, b, hd, gain, glow, cr, cg, cb);
      }
      // Schlüssel aus Zeichen, Kopf und (vergröberter) Farbe/Helligkeit: nur bei Änderung neu zeichnen
      uint32_t key = glyph < 0 ? 0
                               : ((uint32_t)(glyph + 1) << 24) | (hd ? 0x800000 : 0) | ((cr >> 3) << 15) | ((cg >> 3) << 10) |
                                     ((cb >> 3) << 5) | ((m.field ? b : 0) >> 3);
      if (key == f.key[i]) continue;
      f.key[i] = key;
      draw(c, r, glyph, cr, cg, cb, (int)b, hd);
    }
  }
  return visible;
}

// Text (UTF-8, höchstens 32 Byte) in Glyphen-Indizes umsetzen; unbekannte Zeichen -> Leerzeichen
static inline void mx_set_text(MxRun &m, const char *s) {
  m.textLen = 0;
  const uint8_t *p = (const uint8_t *)s;
  while (*p && m.textLen < 32) {
    uint32_t cp = *p++;
    if (cp >= 0xC0 && (*p & 0xC0) == 0x80) {   // zwei Byte reichen für Umlaute und ß
      cp = ((cp & 0x1F) << 6) | (*p++ & 0x3F);
      while ((*p & 0xC0) == 0x80) p++;
    } else if (cp >= 0x80) {
      while ((*p & 0xC0) == 0x80) p++;
      cp = '?';
    }
    uint16_t idx = 255;
    for (const auto &e : MX_TEXTMAP)
      if (e.cp == cp) { idx = e.idx; break; }
    m.text[m.textLen++] = idx;
  }
}
