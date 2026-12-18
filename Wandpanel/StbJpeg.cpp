// JPEG-Dekodierung mit stb_image (public domain, https://github.com/nothings/stb) –
// kann im Gegensatz zu TJpgDec auch progressive JPEGs, wie sie picsum.photos liefert.
// Alle Puffer liegen im PSRAM, nur während des Dekodierens (Größen siehe StbJpeg.h).
#include "StbJpeg.h"
#include "config.h"
#include <esp_heap_caps.h>

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_MALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM)
#define STBI_REALLOC(p, sz) heap_caps_realloc((p), (sz), MALLOC_CAP_SPIRAM)
#define STBI_FREE(p) heap_caps_free(p)
#define STBI_ASSERT(x) ((void)0)
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace StbJpeg {

// ---------------- Skalieren ----------------
// Verkleinern: Mittelwert über alle Quellpixel, Vergrößern: nächster Nachbar (kommt praktisch nicht vor)
struct Scaler {
  int SW, SH, offX, offY, y = 0, rows = 0;
  uint32_t *acc = nullptr;
  uint16_t *out = nullptr;
  uint32_t mul = 256;

  static const int PW = SCREEN_W, PH = SCREEN_H;

  bool begin(int W, int H) {
    SW = W;
    SH = (int)((int64_t)W * PH / PW);
    if (SH > H) { SH = H; SW = (int)((int64_t)H * PW / PH); }
    if (SW < 1 || SH < 1) return false;
    offX = (W - SW) / 2;
    offY = (H - SH) / 2;
    acc = (uint32_t *)heap_caps_calloc(PW * 3, sizeof(uint32_t), MALLOC_CAP_SPIRAM);
    return acc != nullptr;
  }
  ~Scaler() { heap_caps_free(acc); }

  void line(int sy, const uint8_t *rgb) {
    while (y < PH) {
      int sy0 = offY + y * SH / PH, sy1 = max(sy0 + 1, offY + (y + 1) * SH / PH);
      if (sy < sy0) return;
      for (int x = 0; x < PW; x++) {
        int sx0 = offX + x * SW / PW, sx1 = max(sx0 + 1, offX + (x + 1) * SW / PW);
        const uint8_t *p = rgb + (size_t)sx0 * 3;
        uint32_t *a = acc + x * 3;
        for (int sx = sx0; sx < sx1; sx++, p += 3) { a[0] += p[0]; a[1] += p[1]; a[2] += p[2]; }
      }
      rows++;
      if (sy + 1 < sy1) return;
      uint16_t *o = out + (size_t)y * PW;
      for (int x = 0; x < PW; x++) {
        int sx0 = offX + x * SW / PW, sx1 = max(sx0 + 1, offX + (x + 1) * SW / PW);
        uint32_t c = (uint32_t)(sx1 - sx0) * rows, *a = acc + x * 3;
        uint32_t r = a[0] / c * mul >> 8, g = a[1] / c * mul >> 8, b = a[2] / c * mul >> 8;
        o[x] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
      }
      memset(acc, 0, PW * 3 * sizeof(uint32_t));
      rows = 0;
      y++;   // beim Vergrößern gehört dieselbe Quellzeile auch zur nächsten Zielzeile
    }
  }
};

static String reason() {
  const char *why = stbi_failure_reason();
  if (why && !strcmp(why, "outofmem"))
    return "zu wenig Arbeitsspeicher, PSRAM frei " + String((int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10)) + " kB";
  return String("Bild nicht lesbar (") + (why ? why : "unbekannt") + ")";
}

// entspricht load_jpeg_image() aus stb_image für drei Farbkanäle, gibt die Zeilen aber einzeln weiter
static bool run(stbi__jpeg *z, const Target &t, int *w, int *h, String &err) {
  z->s->img_n = 0;
  if (!stbi__decode_jpeg_image(z)) { err = reason(); return false; }
  int W = z->s->img_x, H = z->s->img_y, nc = z->s->img_n;
  *w = W;
  *h = H;
  if (nc < 1) { err = "Bild nicht lesbar"; return false; }
  bool isRgb = nc == 3 && (z->rgb == 3 || (z->app14_color_transform == 0 && !z->jfif));
  stbi__resample rs[4];
  uint8_t *co[4] = {nullptr, nullptr, nullptr, nullptr};
  for (int k = 0; k < nc; k++) {
    // Koeffizienten (zwei Drittel des Speichers) werden nach dem Entpacken nicht mehr gebraucht
    if (z->img_comp[k].raw_coeff) {
      STBI_FREE(z->img_comp[k].raw_coeff);
      z->img_comp[k].raw_coeff = nullptr;
      z->img_comp[k].coeff = nullptr;
    }
    z->img_comp[k].linebuf = (stbi_uc *)stbi__malloc(W + 3);
    if (!z->img_comp[k].linebuf) { err = "zu wenig Arbeitsspeicher"; return false; }
    stbi__resample *r = &rs[k];
    r->hs = z->img_h_max / z->img_comp[k].h;
    r->vs = z->img_v_max / z->img_comp[k].v;
    r->ystep = r->vs >> 1;
    r->w_lores = (W + r->hs - 1) / r->hs;
    r->ypos = 0;
    r->line0 = r->line1 = z->img_comp[k].data;
    if (r->hs == 1 && r->vs == 1) r->resample = resample_row_1;
    else if (r->hs == 1 && r->vs == 2) r->resample = stbi__resample_row_v_2;
    else if (r->hs == 2 && r->vs == 1) r->resample = stbi__resample_row_h_2;
    else if (r->hs == 2 && r->vs == 2) r->resample = z->resample_row_hv_2_kernel;
    else r->resample = stbi__resample_row_generic;
  }
  Scaler sc;
  sc.mul = t.mul;
  uint8_t *row = (uint8_t *)stbi__malloc((size_t)W * 3 + 4);
  sc.out = t.buffer(t.ctx);
  bool ok = row && sc.out && sc.begin(W, H);
  if (!ok) err = "zu wenig Arbeitsspeicher";
  for (int j = 0; ok && j < H; j++) {
    for (int k = 0; k < nc; k++) {
      stbi__resample *r = &rs[k];
      int bot = r->ystep >= (r->vs >> 1);
      co[k] = r->resample(z->img_comp[k].linebuf, bot ? r->line1 : r->line0, bot ? r->line0 : r->line1, r->w_lores, r->hs);
      if (++r->ystep >= r->vs) {
        r->ystep = 0;
        r->line0 = r->line1;
        if (++r->ypos < z->img_comp[k].y) r->line1 += z->img_comp[k].w2;
      }
    }
    uint8_t *o = row;
    if (nc == 3 && isRgb) {
      for (int i = 0; i < W; i++, o += 3) { o[0] = co[0][i]; o[1] = co[1][i]; o[2] = co[2][i]; }
    } else if (nc == 4 && z->app14_color_transform == 0) {   // CMYK
      for (int i = 0; i < W; i++, o += 3)
        for (int c = 0; c < 3; c++) o[c] = stbi__blinn_8x8(co[c][i], co[3][i]);
    } else if (nc >= 3) {
      z->YCbCr_to_RGB_kernel(o, co[0], co[1], co[2], W, 3);
      if (nc == 4 && z->app14_color_transform == 2)   // YCCK
        for (int i = 0; i < W; i++, o += 3)
          for (int c = 0; c < 3; c++) o[c] = stbi__blinn_8x8(255 - o[c], co[3][i]);
    } else {
      for (int i = 0; i < W; i++, o += 3) o[0] = o[1] = o[2] = co[0][i];
    }
    sc.line(j, row);
    if ((j & 31) == 31) {
      if (t.stop && *t.stop) { err = "abgebrochen"; ok = false; }
      vTaskDelay(1);   // Kern 0 nicht ganz blockieren
    }
  }
  STBI_FREE(row);
  return ok;
}

bool decode(const uint8_t *data, size_t len, const Target &t, int *w, int *h, String &err) {
  stbi__context s;
  stbi__start_mem(&s, data, (int)len);
  stbi__jpeg *j = (stbi__jpeg *)stbi__malloc(sizeof(stbi__jpeg));   // rund 18 kB, zu groß für den Stack
  if (!j) { err = "zu wenig Arbeitsspeicher"; return false; }
  memset(j, 0, sizeof(stbi__jpeg));
  j->s = &s;
  stbi__setup_jpeg(j);
  bool ok = run(j, t, w, h, err);
  stbi__cleanup_jpeg(j);
  STBI_FREE(j);
  return ok;
}

bool info(const uint8_t *data, size_t len, int *w, int *h) {
  int n = 0;
  return stbi_info_from_memory(data, (int)len, w, h, &n) != 0;
}

}  // namespace StbJpeg
