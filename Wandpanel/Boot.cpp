// Startanimation: Matrix-Regen, der den Panelnamen bildet, Logo mit Fortschrittsring oder eigenes Bild.
//
// Matrix: LVGL zeichnet die Oberfläche schon im Hintergrund, capture() leitet sie in einen Puffer um. Am Ende
// läuft in jeder Spalte ein Tropfen nach unten und legt sie Zelle für Zelle frei.
// Logo und Bild sind normale LVGL-Objekte über allem (lv_layer_sys).
// Der Arbeitsspeicher liegt ganz im PSRAM: Beim Start bauen WLAN und Server ihre Puffer im internen RAM auf,
// Lücken dazwischen würden später den verschlüsselten Verbindungen (Update) fehlen.
#include "Boot.h"
#include "config.h"
#include "MatrixCore.h"
#include "Matrix.h"
#include "Board.h"
#include "Settings.h"
#include "Layout.h"
#include "Gui.h"
#include "GuiInternal.h"
#include "Link.h"
#include "Net.h"
#include <FFat.h>
#include <Preferences.h>
#include <lvgl.h>

namespace Boot {

enum Mode : uint8_t { OFF, MATRIX, LOGO, IMAGE };
static const uint32_t FRAME_MS = 40;
static const uint32_t MAX_MS = 4000;          // danach auch ohne WLAN überblenden
static const uint32_t FADE_MS = 400;          // Logo und Bild
static const uint32_t DROP_MS = 650, SPREAD_MS = 350;   // Matrix: Fallzeit und Versatz der Spalten am Ende

static Mode mode = OFF;
static bool testing = false;
static uint32_t t0 = 0, endAt = 0, lastFrame = 0, readyAt = 0, frames = 0;
static bool ending = false;

static uint16_t to565(uint32_t c) { return mx_rgb565((c >> 16) & 255, (c >> 8) & 255, c & 255); }

static Mode modeOf(JsonObjectConst c) {
  const char *m = c["mode"] | "matrix";
  return !strcmp(m, "off") ? OFF : !strcmp(m, "logo") ? LOGO : !strcmp(m, "image") ? IMAGE : MATRIX;
}

static void fillRect(int x, int y, int w, int h, uint16_t col) {
  static uint16_t line[SCREEN_W];
  for (int i = 0; i < w; i++) line[i] = col;
  for (int i = 0; i < h; i++) Board::gfx->draw16bitRGBBitmap(x, y + i, line, w, 1);
}

// ---------------- Bild ----------------
// /boot.img: "WB", Breite, Höhe, Hintergrundfarbe (RGB565), dann die Pixel (RGB565), alles little endian
static const int IMG_HEAD = 8;

static bool imgHead(const String &path, uint16_t h[4]) {
  if (!FFat.exists(path)) return false;
  File f = FFat.open(path);
  if (!f) return false;
  bool ok = f.read((uint8_t *)h, IMG_HEAD) == IMG_HEAD && h[0] == 0x4257 && h[1] && h[2] && h[1] <= SCREEN_W &&
            h[2] <= SCREEN_H && f.size() == IMG_HEAD + (size_t)h[1] * h[2] * 2;
  f.close();
  return ok;
}
bool validImage(const String &path) {
  uint16_t h[4];
  return imgHead(path, h);
}

static lv_image_dsc_t imgDsc;
static uint8_t *imgData = nullptr;
static uint16_t imgBg = 0;
static bool imgLoad() {
  uint16_t h[4];
  if (!imgHead(BOOT_IMG, h)) return false;
  size_t n = (size_t)h[1] * h[2] * 2;
  imgData = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
  if (!imgData) return false;
  File f = FFat.open(BOOT_IMG);
  f.seek(IMG_HEAD);
  bool ok = f.read(imgData, n) == n;
  f.close();
  if (!ok) { heap_caps_free(imgData); imgData = nullptr; return false; }
  memset(&imgDsc, 0, sizeof(imgDsc));
  imgDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  imgDsc.header.cf = LV_COLOR_FORMAT_RGB565;
  imgDsc.header.w = h[1];
  imgDsc.header.h = h[2];
  imgDsc.header.stride = h[1] * 2;
  imgDsc.data = imgData;
  imgDsc.data_size = n;
  imgBg = h[3];
  return true;
}

// ---------------- Standbild ----------------
static const int RING = 132, RING_W = 7, RING_DY = -34;   // Fortschrittsring (Logo)

struct Still { uint8_t mode = OFF; uint16_t bg = 0, fg = 0; };
static Still known;
static bool knownRead = false;

static void readKnown() {
  if (knownRead) return;
  knownRead = true;
  Preferences p;
  if (!p.begin("boot", true)) return;   // gibt es beim ersten Start noch nicht
  known.mode = p.getUChar("mode", OFF);
  known.bg = p.getUShort("bg", 0);
  known.fg = p.getUShort("fg", 0);
  p.end();
}

bool still(bool crashed) {
  readKnown();
  if (crashed || known.mode == OFF) return false;
  fillRect(0, 0, SCREEN_W, SCREEN_H, known.bg);
  if (known.mode == MATRIX) {
    fillRect(24, 24, 12, 20, known.fg);   // Cursor
  } else if (known.mode == LOGO) {
    // leerer Ring genau dort, wo ihn gleich LVGL zeichnet
    static uint16_t row[RING];
    const float ro = RING / 2.0f, ri = ro - RING_W;
    for (int y = 0; y < RING; y++) {
      for (int x = 0; x < RING; x++) {
        float d = hypotf(x + 0.5f - ro, y + 0.5f - ro);
        float a = constrain(min(ro - d, d - ri) + 0.5f, 0.0f, 1.0f);
        auto mix = [&](int sh, int mask) {
          int b = (known.bg >> sh) & mask, f = (known.fg >> sh) & mask;
          return (uint16_t)((int)(b + (f - b) * a + 0.5f) << sh);
        };
        row[x] = mix(11, 31) | mix(5, 63) | mix(0, 31);
      }
      Board::gfx->draw16bitRGBBitmap((SCREEN_W - RING) / 2, (SCREEN_H - RING) / 2 + RING_DY + y, row, RING, 1);
    }
  }
  return true;
}

void remember() {
  readKnown();
  Still s;
  s.mode = modeOf(Layout::doc()["boot"]);
  uint16_t h[4];
  if (s.mode == IMAGE && !imgHead(BOOT_IMG, h)) s.mode = LOGO;
  if (s.mode == MATRIX) s.fg = to565(Gui::parseColor(settings.mxColor.c_str(), 0x00ff41));
  if (s.mode == LOGO) { s.bg = to565(Gui::th.bg); s.fg = to565(Gui::th.btn); }
  if (s.mode == IMAGE) s.bg = h[3];
  if (s.mode == known.mode && s.bg == known.bg && s.fg == known.fg) return;
  known = s;
  Preferences p;
  if (!p.begin("boot", false)) return;
  p.putUChar("mode", s.mode);
  p.putUShort("bg", s.bg);
  p.putUShort("fg", s.fg);
  p.end();
}

// ---------------- Matrix-Regen ----------------
enum Kind : uint8_t { K_RAIN, K_NAME, K_HEAD, K_FREE };   // Regen, Teil des Namens, Tropfen am Ende, freigelegt
struct Mx {
  MxRun m;
  MxFrame fr;
  uint32_t *color;
  uint8_t *glyph, *bright, *shape, *kind, *dirty, *fresh;   // shape: Zelle gehört zum Namen; fresh: LVGL hat neu gezeichnet
  uint8_t *mask;                 // Form des Namens, SCREEN_W x maskH ab Zeile maskY
  int maskY, maskH;
  uint16_t *row;                 // eine Zeichenzeile
  uint16_t *snap;                // fertige Oberfläche (nullptr: kein Platz, dann nur ausblenden)
};
static Mx *mx = nullptr;

static void mxFree() {
  if (!mx) return;
  if (mx->snap) heap_caps_free(mx->snap);
  if (mx->mask) heap_caps_free(mx->mask);
  if (mx->row) heap_caps_free(mx->row);
  heap_caps_free(mx);
  mx = nullptr;
}

// Namen in großer Schrift als Form: mit der 28er Schrift zeichnen und weich hochrechnen, bei Bedarf zweizeilig
static void buildMask(const String &text) {
  const lv_font_t *font = &font_text_28;
  String l[2] = {text, ""};
  auto width = [&](const String &s) {
    lv_obj_t *lb = Gui::mkLabel(lv_layer_top(), font, s.c_str());
    lv_obj_update_layout(lb);
    int w = lv_obj_get_width(lb);
    lv_obj_delete(lb);
    return w;
  };
  int lines = 1, w = width(text);
  if (w > SCREEN_W / 3) {   // am Leerzeichen trennen, das der Mitte am nächsten liegt
    int best = -1, mid = text.length() / 2;
    for (int i = 1; i < (int)text.length() - 1; i++)
      if (text[i] == ' ' && (best < 0 || abs(i - mid) < abs(best - mid))) best = i;
    if (best > 0) {
      l[0] = text.substring(0, best);
      l[1] = text.substring(best + 1);
      lines = 2;
      w = max(width(l[0]), width(l[1]));
    }
  }
  if (w < 1) return;
  const int ch = mx->m.grid->ch, lh = lv_font_get_line_height(font);
  const float scale = min(min((SCREEN_W - 48) / (float)w, 4.2f), (SCREEN_H * 0.6f) / (lh * lines));
  const int cw = w + 4, cH = lh * lines;
  mx->maskH = min(SCREEN_H, ((int)(cH * scale) / ch + 2) * ch);
  mx->maskY = (SCREEN_H - mx->maskH) / 2 / ch * ch;
  uint8_t *buf = (uint8_t *)heap_caps_malloc((cw + 16) * cH * 4 + 64, MALLOC_CAP_SPIRAM);
  mx->mask = (uint8_t *)heap_caps_calloc(SCREEN_W * mx->maskH, 1, MALLOC_CAP_SPIRAM);
  if (buf && mx->mask) {
    lv_obj_t *cv = lv_canvas_create(lv_layer_top());
    lv_obj_add_flag(cv, LV_OBJ_FLAG_HIDDEN);   // nur Zeichenfläche
    lv_canvas_set_buffer(cv, lv_draw_buf_align(buf, LV_COLOR_FORMAT_ARGB8888), cw, cH, LV_COLOR_FORMAT_ARGB8888);
    lv_canvas_fill_bg(cv, lv_color_hex(0), LV_OPA_TRANSP);
    lv_layer_t layer;
    lv_canvas_init_layer(cv, &layer);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = font;
    d.align = LV_TEXT_ALIGN_CENTER;
    d.color = lv_color_hex(0xffffff);
    for (int i = 0; i < lines; i++) {
      d.text = l[i].c_str();
      lv_area_t a = {0, i * lh, cw - 1, (i + 1) * lh - 1};
      lv_draw_label(&layer, &d, &a);
    }
    lv_canvas_finish_layer(cv, &layer);
    const lv_draw_buf_t *db = lv_canvas_get_draw_buf(cv);
    const uint8_t *src = db->data;
    const int stride = db->header.stride;
    auto at = [&](int x, int y) -> int {
      return x < 0 || y < 0 || x >= cw || y >= cH ? 0 : src[y * stride + x * 4 + 3];
    };
    const float ox = (SCREEN_W - cw * scale) / 2, oy = (mx->maskH - cH * scale) / 2;
    for (int y = 0; y < mx->maskH; y++) {
      float sy = (y + 0.5f - oy) / scale - 0.5f;
      int y0 = (int)floorf(sy);
      int fy = (int)((sy - y0) * 256);
      if (y0 < -1 || y0 >= cH) continue;
      for (int x = 0; x < SCREEN_W; x++) {
        float sx = (x + 0.5f - ox) / scale - 0.5f;
        int x0 = (int)floorf(sx);
        if (x0 < -1 || x0 >= cw) continue;
        int fx = (int)((sx - x0) * 256);
        int v = ((at(x0, y0) * (256 - fx) + at(x0 + 1, y0) * fx) * (256 - fy) +
                 (at(x0, y0 + 1) * (256 - fx) + at(x0 + 1, y0 + 1) * fx) * fy) >> 16;
        mx->mask[y * SCREEN_W + x] = constrain((v - 70) * 5 / 2, 0, 255);   // Kanten nach dem Hochrechnen schärfen
      }
    }
    lv_obj_delete(cv);
  }
  if (buf) heap_caps_free(buf);
  if (!mx->mask) return;
  const MxGrid &g = *mx->m.grid;
  for (int r = mx->maskY / g.ch; r < (mx->maskY + mx->maskH) / g.ch && r < g.rows; r++)
    for (int c = 0; c < g.cols; c++) {
      int top = 0;
      for (int y = 0; y < g.ch; y++)
        for (int x = 0; x < g.cw; x++)
          top = max(top, (int)mx->mask[(r * g.ch + y - mx->maskY) * SCREEN_W + c * g.cw + x]);
      mx->shape[r * g.cols + c] = top > 40;
    }
}

static bool mxStart(const String &text) {
  const MxGrid &g = MX_GRIDS[1];
  const int n = g.cols * g.rows;
  const size_t head = (sizeof(Mx) + 7) & ~7;
  mx = (Mx *)heap_caps_calloc(1, head + (size_t)n * (4 + 4 + 8), MALLOC_CAP_SPIRAM);
  if (!mx) return false;
  mx->m = MxRun();
  mx->fr = MxFrame();
  uint8_t *p = (uint8_t *)mx + head;
  mx->fr.key = (uint32_t *)p; p += n * 4;
  mx->color = (uint32_t *)p; p += n * 4;
  uint8_t **parts[] = {&mx->fr.bright, &mx->fr.head, &mx->glyph, &mx->bright, &mx->shape, &mx->kind, &mx->dirty, &mx->fresh};
  for (auto q : parts) { *q = p; p += n; }
  mx->fr.n = n;
  mx->fr.reset();
  memset(mx->glyph, 255, n);
  mx->row = (uint16_t *)heap_caps_malloc(SCREEN_W * g.ch * 2, MALLOC_CAP_SPIRAM);
  if (!mx->row) { mxFree(); return false; }
  const size_t full = (size_t)SCREEN_W * SCREEN_H * 2;
  if (ESP.getFreePsram() > full + 600 * 1024) mx->snap = (uint16_t *)heap_caps_calloc(full, 1, MALLOC_CAP_SPIRAM);
  uint32_t c = Gui::parseColor(settings.mxColor.c_str(), 0x00ff41);
  mx->m.r = c >> 16;
  mx->m.g = c >> 8;
  mx->m.b = c;
  mx->m.seed = esp_random();
  mx->m.spd = 170;
  mx->m.dens = 75;
  mx->m.grid = &g;
  buildMask(text);
  fillRect(0, 0, SCREEN_W, SCREEN_H, 0);
  return true;
}

bool capture(int x1, int y1, int x2, int y2, const uint16_t *px) {
  if (!mx) return false;
  if (!mx->snap) return true;   // kein Puffer: am Ende wird alles neu gezeichnet
  const int w = x2 - x1 + 1;
  for (int y = y1; y <= y2; y++, px += w) memcpy(mx->snap + y * SCREEN_W + x1, px, w * 2);
  const MxGrid &g = *mx->m.grid;
  for (int r = y1 / g.ch; r <= min(y2 / g.ch, g.rows - 1); r++)
    for (int c = x1 / g.cw; c <= min(x2 / g.cw, g.cols - 1); c++) mx->fresh[r * g.cols + c] = 1;
  return true;
}

// Zelle im Namen: innerhalb der Buchstaben eine leuchtende Fläche mit hellen Zeichen, außerhalb der Regen
static void drawNameCell(int c, int r, uint16_t *out, int stride) {
  const MxRun &m = mx->m;
  const MxGrid &g = *m.grid;
  const int i = r * g.cols + c, gl = mx->glyph[i], b = mx->bright[i];
  const uint32_t col = mx->color[i];
  const int o[3] = {(int)(col >> 16), (int)(col >> 8 & 255), (int)(col & 255)}, base[3] = {m.r, m.g, m.b};
  const int wht = 110 + b * 110 / 255;
  int lo[3], hi[3];
  for (int k = 0; k < 3; k++) {
    lo[k] = base[k] * 160 / 255;
    hi[k] = (base[k] * (255 - wht) + 255 * wht) / 255;
  }
  const uint8_t *bits = gl == 255 ? nullptr : mx_glyph_bits(g, gl);
  for (int y = 0; y < g.ch; y++, out += stride) {
    const uint8_t *mk = mx->mask + (r * g.ch + y - mx->maskY) * SCREEN_W + c * g.cw;
    for (int x = 0; x < g.cw; x++) {
      int q = 0;
      if (bits) { uint8_t v = bits[(y * g.cw + x) >> 1]; q = x & 1 ? v & 15 : v >> 4; }
      int v[3];
      for (int k = 0; k < 3; k++) {
        int in = lo[k] + (hi[k] - lo[k]) * q / 15, ou = o[k] * q / 15;
        v[k] = (in * mk[x] + ou * (255 - mk[x])) / 255;
      }
      out[x] = mx_rgb565(v[0], v[1], v[2]);
    }
  }
}

static void mxDraw() {
  const MxGrid &g = *mx->m.grid;
  Board::gfx->startWrite();
  for (int r = 0; r < g.rows; r++) {
    uint8_t *d = mx->dirty + r * g.cols;
    for (int c = 0; c < g.cols;) {
      if (!d[c]) { c++; continue; }
      int c1 = c;
      while (c < g.cols && d[c]) c++;
      const int w = (c - c1) * g.cw;
      for (int k = c1; k < c; k++) {
        const int i = r * g.cols + k;
        uint16_t *out = mx->row + (k - c1) * g.cw;
        if (mx->kind[i] == K_FREE) {
          for (int y = 0; y < g.ch; y++)
            memcpy(out + y * w, mx->snap + (r * g.ch + y) * SCREEN_W + k * g.cw, g.cw * 2);
        } else if (mx->kind[i] == K_NAME) {
          drawNameCell(k, r, out, w);
        } else {
          uint32_t col = mx->color[i];
          mx_draw_cell(g, out, w, mx->glyph[i] == 255 ? -1 : mx->glyph[i], col >> 16, (col >> 8) & 255, col & 255);
        }
      }
      Board::gfx->draw16bitRGBBitmap(c1 * g.cw, r * g.ch, mx->row, w, g.ch);
      const int rest = SCREEN_W - g.cols * g.cw;   // 800 ist nicht durch 12 teilbar: Streifen am rechten Rand
      if (rest && c == g.cols && mx->kind[r * g.cols + g.cols - 1] == K_FREE)
        for (int y = 0; y < g.ch; y++)
          Board::gfx->draw16bitRGBBitmap(SCREEN_W - rest, r * g.ch + y, mx->snap + (r * g.ch + y + 1) * SCREEN_W - rest, rest, 1);
    }
  }
  Board::gfx->endWrite();
  memset(mx->dirty, 0, g.cols * g.rows);
}

// ein Bild; liefert true, wenn alles freigelegt bzw. ausgeblendet ist
static bool mxStep(uint32_t now) {
  const MxGrid &g = *mx->m.grid;
  const uint32_t t = now - t0;
  int gain = 256;
  if (t > 1100) gain = max(115, 256 - (int)(t - 1100) / 8);   // Regen tritt hinter den Namen zurück
  const uint32_t te = ending ? now - endAt : 0;
  if (ending && !mx->snap) gain = te >= FADE_MS ? 0 : gain * (int)(FADE_MS - te) / (int)FADE_MS;

  auto light = [&](int c, int r, int i) {
    mx->kind[i] = K_NAME;
    if (mx->glyph[i] == 255) mx->glyph[i] = mx_glyph(mx->m, t, c, r, false);
    mx->dirty[i] = 1;
  };
  mx_render(mx->m, t, gain, 0, mx->fr, [&](int c, int r, int gl, int cr, int cg, int cb, int b, bool) {
    const int i = r * g.cols + c;
    if (mx->kind[i] == K_FREE) return;
    mx->color[i] = gl < 0 ? 0 : (cr << 16) | (cg << 8) | cb;
    mx->bright[i] = gl < 0 ? 0 : b;
    mx->glyph[i] = gl >= 0 ? gl : mx->kind[i] == K_NAME ? mx_glyph(mx->m, t, c, r, false) : 255;
    mx->dirty[i] = 1;
    if (gl >= 0 && mx->shape[i] && mx->kind[i] == K_RAIN && t > 500) light(c, r, i);   // Tropfen deckt den Namen auf
  });
  if (t > 1500 && t < 2500)   // was kein Tropfen getroffen hat, nach und nach ergänzen
    for (int i = 0; i < g.cols * g.rows; i++)
      if (mx->shape[i] && mx->kind[i] == K_RAIN && mx_hash(mx->m.seed, i, 5, 5) % 700 < t - 1500)
        light(i % g.cols, i / g.cols, i);

  bool done = false;
  if (ending && mx->snap) {
    done = te >= DROP_MS + SPREAD_MS;
    for (int c = 0; c < g.cols; c++) {
      int32_t tc = (int32_t)te - (int32_t)(mx_hash(mx->m.seed, c, 1, 8) % SPREAD_MS);
      int y = done ? g.rows : tc < 0 ? -1 : (int)(tc * (g.rows + 1) / DROP_MS);
      for (int r = 0; r < g.rows && r <= y; r++) {
        const int i = r * g.cols + c;
        if (r < y) {
          if (mx->kind[i] != K_FREE || mx->fresh[i]) mx->dirty[i] = 1;
          mx->kind[i] = K_FREE;
          mx->fresh[i] = 0;
        } else if (mx->kind[i] != K_FREE) {
          mx->kind[i] = K_HEAD;
          mx->glyph[i] = mx_glyph(mx->m, t, c, r, true);
          mx->color[i] = (((mx->m.r + 510) / 3) << 16) | (((mx->m.g + 510) / 3) << 8) | ((mx->m.b + 510) / 3);
          mx->dirty[i] = 1;
        }
      }
    }
  } else if (ending) {
    done = te >= FADE_MS;
  }
  mxDraw();
  return done;
}

// ---------------- Logo und Bild ----------------
static lv_obj_t *root = nullptr, *pic = nullptr, *ring = nullptr, *name = nullptr;
static float ringPos = 0;

static void overlayStart(const String &text, const char *icon) {
  root = lv_obj_create(lv_layer_sys());
  lv_obj_remove_style_all(root);
  lv_obj_set_size(root, SCREEN_W, SCREEN_H);
  lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  if (mode == IMAGE) {
    lv_color_t bg = lv_color_make((imgBg >> 11) * 255 / 31, ((imgBg >> 5) & 63) * 255 / 63, (imgBg & 31) * 255 / 31);
    lv_obj_set_style_bg_color(root, bg, 0);
    pic = lv_image_create(root);
    lv_image_set_src(pic, &imgDsc);
    lv_obj_center(pic);
    lv_obj_set_style_opa(pic, 0, 0);
    return;
  }
  lv_obj_set_style_bg_color(root, lv_color_hex(Gui::th.bg), 0);
  lv_obj_set_style_text_color(root, lv_color_hex(Gui::th.text), 0);
  ring = lv_arc_create(root);
  lv_obj_remove_style(ring, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(ring, RING, RING);
  lv_obj_set_style_pad_all(ring, 0, 0);
  lv_obj_align(ring, LV_ALIGN_CENTER, 0, RING_DY);
  lv_arc_set_rotation(ring, 270);
  lv_arc_set_bg_angles(ring, 0, 360);
  lv_arc_set_range(ring, 0, 1000);
  lv_arc_set_value(ring, 0);
  lv_obj_set_style_arc_width(ring, RING_W, LV_PART_MAIN);
  lv_obj_set_style_arc_width(ring, RING_W, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(ring, lv_color_hex(Gui::th.btn), LV_PART_MAIN);
  lv_obj_set_style_arc_color(ring, lv_color_hex(Gui::th.accent), LV_PART_INDICATOR);
  pic = Gui::mkIcon(root, icon, true);
  if (pic) {
    Gui::setIconColor(pic, Gui::th.accent);
    lv_obj_align(pic, LV_ALIGN_CENTER, 0, RING_DY);
    lv_obj_set_style_opa(pic, 0, 0);
  }
  name = Gui::mkLabel(root, &font_text_28, text.c_str());
  lv_obj_set_width(name, SCREEN_W - 40);
  lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(name, LV_ALIGN_CENTER, 0, RING_DY + RING / 2 + 44);
  lv_obj_set_style_opa(name, 0, 0);
  ringPos = 0;
}

static void overlayFree() {
  if (root) lv_obj_delete(root);
  root = pic = ring = name = nullptr;
  if (imgData) heap_caps_free(imgData);
  imgData = nullptr;
}

static bool overlayStep(uint32_t now) {
  const uint32_t t = now - t0;
  static int last = -1;
  auto fade = [&](lv_obj_t *o, uint32_t from, uint32_t ms) {
    if (!o || (t > from + ms + 200)) return;
    int a = t <= from ? 0 : min<int>(255, (t - from) * 255 / ms);
    lv_obj_set_style_opa(o, a, 0);
  };
  fade(pic, 80, mode == IMAGE ? 600 : 400);
  fade(name, 250, 400);
  if (ring) {
    // der Ring folgt dem Verbindungsaufbau und kriecht dazwischen langsam weiter
    float goal = ending ? 1000 : testing ? min(1000.0f, t * 0.45f) : readyAt ? 1000 : Link::adapterConnected() ? 850 : Net::connected() ? 600 : 300;
    if (!ending && !readyAt && !testing) goal += min(120.0f, t * 0.03f);
    ringPos += (goal - ringPos) * (ending ? 0.5f : 0.16f);
    lv_arc_set_value(ring, (int)(ringPos + 2));
  }
  if (!ending) { last = -1; return false; }
  const uint32_t te = now - endAt, wait = ring ? 160 : 0;   // Ring kurz voll zeigen
  if (te < wait) return false;
  int a = te - wait >= FADE_MS ? 0 : 255 - (te - wait) * 255 / FADE_MS;
  if (a != last) lv_obj_set_style_opa(root, a, 0);
  last = a;
  return a == 0;
}

// ---------------- Ablauf ----------------
bool active() { return mode != OFF; }

static bool start(JsonObjectConst c) {
  Mode m = modeOf(c);
  if (m == OFF) return false;
  String text = c["text"] | "";
  text.trim();
  if (!text.length()) text = settings.name;
  const char *icon = c["icon"] | "home";
  if (m == MATRIX && !mxStart(text)) m = LOGO;
  if (m == IMAGE && !imgLoad()) m = LOGO;
  mode = m;
  if (m != MATRIX) overlayStart(text, icon);
  ending = false;
  readyAt = 0;
  frames = 0;
  lastFrame = 0;
  t0 = millis();
  return true;
}

static void finish() {
  const uint32_t t = millis() - t0;
  Serial.printf("[boot] Animation fertig nach %lu ms, %.1f Bilder/s\n", (unsigned long)t, frames * 1000.0f / max<uint32_t>(t, 1));
  const bool redraw = mode == MATRIX && !mx->snap;
  mxFree();
  overlayFree();
  mode = OFF;
  if (redraw) lv_obj_invalidate(lv_screen_active());
  Gui::wake();   // Zeit bis zum Bildschirmschoner beginnt jetzt
}

void begin() {
  testing = false;
  start(Layout::doc()["boot"]);
}

bool test(JsonObjectConst cfg) {
  if (active() || Matrix::running()) return false;
  Gui::wake();
  testing = true;
  bool matrix = modeOf(cfg) == MATRIX;
  if (!start(cfg)) return false;
  if (matrix) lv_obj_invalidate(lv_screen_active());   // Oberfläche in den Puffer zeichnen
  return true;
}

void skip() {
  if (!active() || ending) return;
  ending = true;
  endAt = millis();
}

void abort() {
  if (!active()) return;
  const bool redraw = mode == MATRIX;
  mxFree();
  overlayFree();
  mode = OFF;
  if (redraw) lv_obj_invalidate(lv_screen_active());
}

void loop() {
  if (!active()) return;
  const uint32_t now = millis();
  if (now - lastFrame < FRAME_MS) return;
  lastFrame = now;
  frames++;
  const uint32_t t = now - t0;
  // fertig: Adapter verbunden und einen Moment Zeit für die Werte; ohne eingerichtetes WLAN nicht warten
  if (!readyAt && (Link::adapterConnected() || Net::apActive())) readyAt = now;
  const uint32_t least = mode == MATRIX ? 3000 : 2000;   // so lange, dass man etwas davon hat
  if (!ending && t >= least) {
    if (testing ? t >= least + 500 : (readyAt && now - readyAt > 500) || t >= MAX_MS) skip();
  }
  if (mode == MATRIX ? mxStep(now) : overlayStep(now)) finish();
}

}  // namespace Boot
