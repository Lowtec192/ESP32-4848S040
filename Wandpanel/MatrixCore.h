#pragma once
// Rechenkern für den Matrix-Regen nach docs/matrix-sync.md (Version 1).
// Reines C++ ohne Arduino-Abhängigkeiten, damit er sich auch am PC prüfen lässt
// (tools/matrix_preview.cpp erzeugt daraus Probebilder).
#include <stdint.h>
#include <string.h>
#include "MatrixGlyphs.h"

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

struct MxRun {
  uint32_t seed = 0;
  int spd = 100, dens = 60;
  uint32_t dur = 0;           // s, 0 = endlos
  uint8_t r = 0x00, g = 0xff, b = 0x41;
  uint16_t text[32];          // Glyphen-Index je Zeichen (255 = Leerzeichen)
  int textLen = 0;
};

static const int MX_W = 30, MX_H = 24;      // 480 x 480 bei 16 x 20 je Zelle
static const int MX_P = 400;                 // Fensterlänge in ms

// Helligkeit (0..255) und Kopf je Zelle zur Durchlaufzeit t (ms).
// Liefert die Anzahl sichtbarer Tropfen (0 nach Ablauf von dur = Durchlauf beendet).
static inline int mx_compute(const MxRun &m, int64_t t, uint8_t *bright, uint8_t *head) {
  memset(bright, 0, MX_W * MX_H);
  memset(head, 0, MX_W * MX_H);
  if (t < 0) return 1;
  int64_t vmin = 600LL * m.spd / 100;
  int64_t tmax = (int64_t)(MX_H + 16) * 100000 / (vmin > 0 ? vmin : 1);
  int64_t nTo = t / MX_P, nFrom = (t - tmax) / MX_P;
  if (nFrom < 0) nFrom = 0;
  int visible = 0;
  for (int c = 0; c < MX_W; c++) {
    for (int64_t n = nFrom; n <= nTo; n++) {
      uint32_t nn = (uint32_t)n;
      if ((int)(mx_hash(m.seed, c, nn, 0) % 100) >= m.dens) continue;
      int64_t s = n * MX_P + mx_hash(m.seed, c, nn, 1) % MX_P;
      if (m.dur && s >= (int64_t)m.dur * 1000) continue;
      if (s > t) continue;
      int64_t v = (600 + mx_hash(m.seed, c, nn, 2) % 1000) * (int64_t)m.spd / 100;
      int L = 4 + mx_hash(m.seed, c, nn, 3) % 12;
      int64_t y = (t - s) * v / 100000;
      if (y - L >= MX_H) continue;
      visible++;
      for (int k = 0; k < L; k++) {
        int64_t row = y - k;
        if (row < 0 || row >= MX_H) continue;
        int i = (int)row * MX_W + c;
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
  uint32_t slot = (uint32_t)((t > 0 ? t : 0) / per);
  return mx_hash(m.seed ^ 0xA5A5, c, r, slot) % MX_RAIN_GLYPHS;
}

static inline uint16_t mx_rgb565(int r, int g, int b) {
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Eine Zelle (16 x 20) in einen RGB565-Puffer zeichnen, Hintergrund schwarz.
// out zeigt auf die linke obere Ecke der Zelle, stride = Pixel je Pufferzeile.
static inline void mx_draw_cell(uint16_t *out, int stride, int glyph, int fr, int fg, int fb_) {
  uint16_t lut[16];
  for (int a = 0; a < 16; a++) lut[a] = mx_rgb565(fr * a / 15, fg * a / 15, fb_ * a / 15);
  const uint8_t *g = glyph >= 0 ? MX_GLYPH[glyph] : nullptr;
  uint16_t *row = out;
  for (int y = 0; y < MX_CH; y++, row += stride)
    for (int x = 0; x < MX_CW; x += 2) {
      uint8_t p = g ? g[(y * MX_CW + x) >> 1] : 0;
      row[x] = lut[p >> 4];
      row[x + 1] = lut[p & 15];
    }
}

// Farbe einer Zelle aus Helligkeit, Kopf und Gesamtverstärkung (gain 0..256, 256 = normal).
// Der Kopf geht Richtung Weiß, der Schweif bleibt in der Grundfarbe und wird quadratisch dunkler.
static inline void mx_cell_color(const MxRun &m, uint8_t bright, bool isHead, int gain, int glow, int &r, int &g, int &b) {
  if (isHead) {
    int w = 170 + glow;   // Anteil Weiß
    if (w > 255) w = 255;
    r = (m.r * (255 - w) + 255 * w) / 255;
    g = (m.g * (255 - w) + 255 * w) / 255;
    b = (m.b * (255 - w) + 255 * w) / 255;
  } else {
    int k = bright * bright / 255;   // Verlauf zum Ende hin dunkler
    if (k < 18) k = bright ? 18 : 0;
    r = m.r * k / 255;
    g = m.g * k / 255;
    b = m.b * k / 255;
  }
  r = r * gain / 256;
  g = g * gain / 256;
  b = b * gain / 256;
}

// Zustand zwischen zwei Bildern: was zuletzt in jeder Zelle stand (nur Änderungen zeichnen)
// und welche Zeichen des Texts schon „aufgedeckt“ wurden.
struct MxFrame {
  uint8_t bright[MX_W * MX_H];
  uint8_t head[MX_W * MX_H];
  uint32_t key[MX_W * MX_H];
  uint8_t lit[MX_W];
  void reset() {
    memset(key, 0xff, sizeof(key));
    memset(lit, 0, sizeof(lit));
  }
};

// Ein Bild rechnen; für jede geänderte Zelle wird draw(c, r, glyph, r8, g8, b8) aufgerufen
// (glyph < 0 = leer). gain: Gesamthelligkeit 0..256 (Takt, Ausblenden),
// glow: zusätzliches Leuchten am Kopf (Taktschlag). Liefert die Anzahl sichtbarer Tropfen.
template <typename Draw>
static inline int mx_render(const MxRun &m, int64_t t, int gain, int glow, MxFrame &f, Draw draw) {
  int visible = mx_compute(m, t, f.bright, f.head);
  int textRow = MX_H / 2;
  int tl = m.textLen > MX_W ? MX_W : m.textLen;
  int tc0 = (MX_W - tl) / 2;
  for (int r = 0; r < MX_H; r++) {
    for (int c = 0; c < MX_W; c++) {
      int i = r * MX_W + c;
      uint8_t b = f.bright[i];
      bool hd = f.head[i];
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
        }
      }
      if (glyph < 0 && b) {
        glyph = mx_glyph(m, t, c, r, hd);
        mx_cell_color(m, b, hd, gain, glow, cr, cg, cb);
      }
      // Schlüssel aus Zeichen und (vergröberter) Farbe: nur bei Änderung neu zeichnen
      uint32_t key = glyph < 0 ? 0 : ((uint32_t)(glyph + 1) << 24) | ((cr >> 3) << 16) | ((cg >> 3) << 8) | (cb >> 3);
      if (key == f.key[i]) continue;
      f.key[i] = key;
      draw(c, r, glyph, cr, cg, cb);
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
