#include "config.h"
#include "Snap.h"
#include "GuiInternal.h"
#include "Board.h"
#include "Picsum.h"
#include "Store.h"
#include <esp_heap_caps.h>
#include <lvgl_private.h>

namespace Snap {

static const int W = SCREEN_W, SLOTS = 3;
static const size_t BYTES = (size_t)W * H * 2;
static const size_t RESERVE = 700 * 1024;      // so viel PSRAM bleibt für alles andere frei
static const uint32_t AGAIN_MS = 2000;         // geänderte Nachbarseite höchstens so oft neu zeichnen

struct Slot {
  uint16_t *px = nullptr;
  int page = -1;
  bool ok = false;                 // vollständig gezeichnet
  bool changed = false;            // Inhalt hat sich danach geändert
  int row = 0;                     // so weit ist das Zeichnen
  uint32_t at = 0;
};
static Slot slots[SLOTS];
static uint16_t *strip = nullptr;
static int stripH = 0;

void begin(uint16_t *buf, int lines) {
  strip = buf;
  stripH = lines;
}

static Slot *find(int page) {
  for (auto &s : slots)
    if (s.px && s.page == page) return &s;
  return nullptr;
}

void reset() {
  Board::slideEnd();               // falls gerade gewischt wird: nichts mehr anzeigen, was gleich ungültig ist
  for (auto &s : slots) { s.page = -1; s.ok = false; s.row = 0; }
}

void release() {
  Board::slideEnd();
  for (auto &s : slots) {
    heap_caps_free(s.px);
    s = Slot();
  }
}

void dirty(int page) {
  if (Slot *s = page >= 0 ? find(page) : nullptr) s->changed = true;
}

bool ready(int page) { Slot *s = find(page); return s && s->ok; }
bool stale(int page) { Slot *s = find(page); return !s || !s->ok || s->changed; }

int count() {
  int n = 0;
  for (auto &s : slots) n += s.px != nullptr;
  return n;
}

// Speicher holen, solange genug da ist. Mit drei Seitenbildern sind beide Nachbarn vorbereitet, mit zweien nur einer
static void ensure() {
  static uint32_t last = 0;
  if (count() == SLOTS || (last && millis() - last < 5000)) return;
  last = stampNow();
  for (auto &s : slots)
    if (!s.px && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > BYTES + RESERVE && heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) >= BYTES)
      s.px = (uint16_t *)heap_caps_malloc(BYTES, MALLOC_CAP_SPIRAM);
  if (count() < 2) release();      // eins allein nützt nichts
}

// Platz für ein Seitenbild: sein eigener, ein leerer oder der entbehrlichste. Die Seite keep bleibt
static Slot *take(int page, int keep) {
  if (Slot *s = find(page)) return s;
  Slot *best = nullptr;
  for (auto &s : slots) {
    if (!s.px || (s.page >= 0 && s.page == keep)) continue;
    if (s.page < 0) return &s;
    if (!best || abs(s.page - page) > abs(best->page - page)) best = &s;
  }
  return best;
}

static void claim(Slot &s, int page) {
  if (s.page != page) s.ok = false;
  s.page = page;
  s.row = 0;
}

// h Zeilen ab y der Seite zeichnen: Hintergrund in den Streifenpuffer, LVGL darüber, dann ins Seitenbild.
// Das Zeichnen entspricht lv_snapshot_take_to_draw_buf(), nur streifenweise und mit Hintergrund.
static void drawStrip(Slot &s, lv_obj_t *obj, int y, int h) {
  Gui::pageBgRows(s.page, HDR + y, h, strip);
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  a.y1 += y;
  a.y2 = a.y1 + h - 1;
  a.x2 = a.x1 + W - 1;
  lv_draw_buf_t db;
  lv_draw_buf_init(&db, W, h, LV_COLOR_FORMAT_RGB565, W * 2, strip, (uint32_t)W * h * 2);
  lv_layer_t layer;
  lv_layer_init(&layer);
  layer.draw_buf = &db;
  layer.display = lv_obj_get_display(obj);
  layer.buf_area = a;
  layer.color_format = LV_COLOR_FORMAT_RGB565;
  layer._clip_area = a;
  layer.phy_clip_area = a;
  lv_draw_unit_send_event(nullptr, LV_EVENT_CHILD_CREATED, &layer);
  lv_display_t *was = lv_refr_get_disp_refreshing(), *disp = layer.display;
  lv_layer_t *head = disp->layer_head;
  disp->layer_head = &layer;
  lv_refr_set_disp_refreshing(disp);
  lv_obj_redraw(&layer, obj);
  layer.all_tasks_added = true;
  while (layer.draw_task_head) lv_draw_dispatch();
  disp->layer_head = head;
  lv_refr_set_disp_refreshing(was);
  lv_draw_unit_send_event(nullptr, LV_EVENT_SCREEN_LOAD_START, &layer);
  lv_draw_unit_send_event(nullptr, LV_EVENT_CHILD_DELETED, &layer);
  memcpy(s.px + (size_t)y * W, strip, (size_t)W * h * 2);
}

static bool step(Slot &s) {   // ein Streifen; true = Seite fertig
  lv_obj_t *obj = Gui::pageObj(s.page);
  if (!obj) { s.page = -1; s.ok = false; return true; }
  if (!s.row) {
    s.changed = false;        // was sich ab jetzt ändert, zählt fürs nächste Mal
    lv_obj_update_layout(obj);
  }
  const int h = min(stripH, H - s.row);
  drawStrip(s, obj, s.row, h);
  s.row += h;
  if (s.row < H) return false;
  s.row = 0;
  s.ok = true;
  s.at = millis();
  return true;
}

bool renderNow(int page, int cur) {
  if (!strip || !Gui::pageObj(page)) return false;
  ensure();
  Slot *s = take(page, cur);
  if (!s) return false;
  claim(*s, page);
  while (!step(*s)) {}
  return s->ok;
}

bool capture(int page, int keep) {
  Slot *s = take(page, keep);
  if (!s) return false;
  claim(*s, page);
  Board::readRows(HDR, H, s->px);
  s->ok = true;
  s->changed = false;
  s->at = millis();
  return true;
}

void idle(int cur, int n, int dir) {
  if (!strip || n < 2 || Picsum::decoding()) return;
  ensure();
  const int have = count();
  if (have < 2) return;
  for (auto &s : slots)       // angefangene Seite zuerst
    if (s.px && s.row) {
      if (abs(s.page - cur) == 1) { step(s); return; }
      claim(s, -1);           // wird nicht mehr gebraucht
    }
  int first = cur + (dir < 0 ? -1 : 1), other = cur - (dir < 0 ? -1 : 1);
  if (first < 0 || first >= n) std::swap(first, other);
  for (int p : {first, other}) {
    if (p < 0 || p >= n || (p == other && have < 3)) continue;
    Slot *s = find(p);
    if (s && s->ok && !(s->changed && millis() - s->at > AGAIN_MS)) continue;
    if (!s) s = take(p, p == first ? other : first);
    if (!s) continue;
    claim(*s, p);
    step(*s);
    return;
  }
}

void compose(int left, int right, int off) {
  Slot *a = left < 0 ? nullptr : find(left), *b = right < 0 ? nullptr : find(right);
  const uint16_t *pa = a ? a->px : nullptr, *pb = b ? b->px : nullptr, empty = lv_color_to_u16(lv_color_hex(Gui::th.bg));
  if (!Board::slide(pa, pb, off, HDR, empty)) Board::drawPair(pa, pb, off, HDR, H, empty, strip, stripH);
}

void finish(int page) {
  Slot *s = page < 0 ? nullptr : find(page);
  if (s) Board::gfx->draw16bitRGBBitmap(0, HDR, s->px, W, H);   // solange zeigt das Display noch die Seitenbilder
  Board::slideEnd();
}

}  // namespace Snap
