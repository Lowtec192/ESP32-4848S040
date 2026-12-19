// Kachel „Bild“: zeigt das Bild, auf das ein Datenpunkt verweist (Adresse, Datei in ioBroker, data:-URL).
//
// Laden, Dekodieren und Verkleinern übernimmt der Adapter (ab 0.6.0), hier kommt es in passender Größe an:
//   Panel -> Adapter  {"t":"imgq","n":Nummer,"id","w","h","fit","tag"}
//   Adapter -> Panel  POST /api/tileimg, Inhalt: 64 Byte Kopf "WPI1 <n> <w> <h> <565|565a8|jpg> <tag>", dann das Bild; oder
//                     {"t":"img","n","none"|"same"|"error"}
//                     {"t":"img","id","new":true}   Datenpunkt neu geschrieben, Wert gleich
// Es läuft immer nur eine Anfrage. Geladen wird für die sichtbare Seite, solange der Bildschirm an ist; die anderen
// Seiten folgen, wenn genug PSRAM frei ist. JPEGs dekodiert ein eigener Task, damit die Bedienung flüssig bleibt.
//
// Felder der Kachel: state = Datenpunkt, fit = "cover" (füllen) oder leer (ganz zeigen), every = neu laden alle … s
#include "GuiInternal.h"
#include "Gui.h"
#include "config.h"
#include "Values.h"
#include "Link.h"
#include "Store.h"
#include "Snap.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <map>
#if __has_include(<libs/tjpgd/tjpgd.h>)
#include <libs/tjpgd/tjpgd.h>
#else
#include <src/libs/tjpgd/tjpgd.h>
#endif

namespace Gui {

static const uint32_t ANSWER_MS = 45000;          // der Adapter lädt bis zu 15 s und rechnet dann um
static const uint32_t AGAIN_MS = 10000;           // gleicher Wert neu geschrieben: höchstens so oft nachsehen
static const size_t RESERVE = 500 * 1024;         // so viel PSRAM bleibt immer frei
static const size_t RESERVE_AHEAD = (size_t)SCREEN_W * SCREEN_H * 9 / 2 + 600 * 1024;   // fürs Vorladen anderer Seiten

// Ein Bild; bleibt beim Neuaufbau der Oberfläche erhalten. Kacheln mit gleichem Datenpunkt und gleicher Größe teilen es
struct Pic {
  String id, tag, err;
  bool cover = false;
  int w = 0, h = 0;                // Platz auf der Kachel
  uint8_t *data = nullptr;
  lv_image_dsc_t dsc;
  uint32_t got = 0;                // letzte Antwort (millis)
  uint32_t rev = 1, asked = 0, shown = 0;   // Stand des Datenpunkts: aktuell, zuletzt beantwortet, im Bild
  bool again = false;
  uint8_t fails = 0;
};
static std::map<String, Pic *> pics;

static struct { int n = 0; Pic *p = nullptr; uint32_t at = 0, rev = 0; } ask;   // laufende Anfrage
static int askNo = 0;

static struct {
  Pic *p = nullptr;
  uint8_t *jpg = nullptr;
  size_t len = 0, pos = 0;
  uint16_t *out = nullptr;
  int w = 0, h = 0;
  uint32_t rev = 0;
  String tag;
  volatile uint8_t state = 0;      // 0 frei, 1 arbeitet, 2 fertig, 3 Fehler
} job;

// ---------------- Kachel ----------------
static int labelRow(Tile &t) {
  return t.label ? lv_font_get_line_height(lv_obj_get_style_text_font(t.label, LV_PART_MAIN)) + 4 : 0;
}

static Pic *picOf(Tile &t) {
  auto it = pics.find(t.pic);
  return it == pics.end() ? nullptr : it->second;
}

static void show(Tile &t) {
  Pic *p = picOf(t);
  if (!p || !t.ctrl) return;
  if (p->data) {
    Snap::dirty(pageOf(t.obj));
    t.sig = "";
    lv_image_set_src(t.ctrl, &p->dsc);
    lv_obj_remove_flag(t.ctrl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(t.ctrl);
    lv_obj_add_flag(t.icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(t.value, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_image_set_src(t.ctrl, nullptr);
  lv_obj_add_flag(t.ctrl, LV_OBJ_FLAG_HIDDEN);
  bool bad = false;
  String s;
  if (!t.state.length()) s = "Datenpunkt fehlt";
  else if (!Link::adapterConnected()) s = "keine Verbindung";
  else if (!Values::get(t.state, "").length()) s = "kein Bild";
  else if (!Store::images()) s = "Adapter ab 0.6.0 nötig";
  else if (p->err.length()) { s = p->err; bad = true; }
  else s = p->asked == p->rev ? "kein Bild" : "lädt …";
  if (s == t.sig) return;          // läuft zweimal je Sekunde
  Snap::dirty(pageOf(t.obj));
  t.sig = s;
  lv_label_set_text(t.icon, iconGlyph(bad ? "image-off-outline" : "image-outline"));
  lv_label_set_text(t.value, s.c_str());
  // Icon und Text zusammen in die Mitte; lange Meldungen mehrzeilig, soweit Platz ist
  const bool cover = p->cover;
  const int gap = 4, ic = lv_font_get_line_height(&font_icon_24), line = lv_font_get_line_height(&font_text_16);
  const int w = t.pxW - 16, dy = cover ? 0 : -labelRow(t) / 2, maxH = max(line, (p->h - ic - gap) / line * line);
  lv_point_t sz;
  lv_text_get_size(&sz, s.c_str(), &font_text_16, 0, 0, w, LV_TEXT_FLAG_NONE);
  const int th = min((int)sz.y, maxH), top = dy - (ic + gap + th) / 2;
  lv_obj_set_size(t.value, w, th);
  lv_obj_align(t.icon, LV_ALIGN_CENTER, 0, top + ic / 2);
  lv_obj_align(t.value, LV_ALIGN_CENTER, 0, top + ic + gap + th / 2);
  lv_obj_remove_flag(t.icon, LV_OBJ_FLAG_HIDDEN);
  lv_obj_remove_flag(t.value, LV_OBJ_FLAG_HIDDEN);
}

static void showAll(Pic *p) {
  for (auto &t : tiles)
    if (t.type == T_IMAGE && picOf(t) == p) show(t);
}

void imageBuild(Tile &t, const char *label, const lv_font_t *font) {
  lv_obj_t *o = t.obj;
  const bool cover = !strcmp(t.cfg["fit"] | "", "cover");
  lv_obj_set_style_pad_all(o, 0, 0);
  if (*label) {
    t.label = mkLabel(o, font, label);
    lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
  }
  const int lh = labelRow(t), pad = cover ? 0 : 8;
  const int w = t.pxW - 2 * pad, h = t.pxH - 2 * pad - (cover ? 0 : lh), dy = cover ? 0 : -lh / 2;
  t.ctrl = lv_image_create(o);
  lv_obj_align(t.ctrl, LV_ALIGN_CENTER, 0, dy);
  if (cover) lv_obj_set_style_radius(t.ctrl, lv_obj_get_style_radius(o, LV_PART_MAIN), 0);   // Ecken wie die Kachel
  t.icon = mkLabel(o, &font_icon_24, "");
  lv_obj_set_style_text_opa(t.icon, 150, 0);
  t.value = mkLabel(o, &font_text_16, "");
  lv_label_set_long_mode(t.value, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_align(t.value, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_opa(t.value, 190, 0);
  if (t.label) {
    lv_obj_move_foreground(t.label);
    if (cover) {   // auf dem Bild: dunkles Feld hinter der Schrift
      lv_obj_set_style_bg_color(t.label, lv_color_hex(0x000000), 0);
      lv_obj_set_style_bg_opa(t.label, 130, 0);
      lv_obj_set_style_radius(t.label, 8, 0);
      lv_obj_set_style_pad_hor(t.label, 8, 0);
      lv_obj_set_style_pad_ver(t.label, 2, 0);
      if (!t.cfg["textColor"].is<const char *>()) lv_obj_set_style_text_color(t.label, lv_color_white(), 0);
      lv_obj_set_style_max_width(t.label, t.pxW - 12, 0);
      lv_obj_set_height(t.label, lh);
      lv_obj_align(t.label, LV_ALIGN_BOTTOM_LEFT, 6, -6);
    } else {
      lv_obj_set_size(t.label, t.pxW - 20, lh - 4);
      lv_obj_set_style_text_opa(t.label, 190, 0);
      lv_obj_align(t.label, LV_ALIGN_BOTTOM_LEFT, 10, -8);
    }
  }
  t.pic = t.state + "|" + String(w) + "x" + String(h) + (cover ? "c" : "");
  if (!picOf(t)) {
    Pic *p = new Pic;
    p->id = t.state;
    p->w = w;
    p->h = h;
    p->cover = cover;
    pics[t.pic] = p;
  }
}

void imageRefresh(Tile &t) { show(t); }

void imageValue(const String &id) {
  for (auto &kv : pics)
    if (kv.second->id == id) { kv.second->rev++; kv.second->fails = 0; }
}

// ---------------- Speicher ----------------
static void drop(Pic *p) {
  if (!p->data) return;
  uint8_t *d = p->data;
  p->data = nullptr;
  p->tag = "";
  showAll(p);                      // erst die Kacheln lösen, dann freigeben
  heap_caps_free(d);
}

static bool onScreen(Tile &t) {
  int pg = pageOf(t.obj);
  return pg < 0 ? menuIsOpen() : pg == page();
}

static bool onScreen(Pic *p) {
  for (auto &t : tiles)
    if (t.type == T_IMAGE && picOf(t) == p && onScreen(t)) return true;
  return false;
}

// Platz schaffen: zuerst Bilder anderer Seiten, sie werden beim Öffnen neu geladen
static bool room(size_t need, Pic *keep) {
  auto enough = [&]() {
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > need + RESERVE &&
           heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) > need;
  };
  for (auto &kv : pics) {
    if (enough()) return true;
    if (kv.second != keep && kv.second->data && !onScreen(kv.second)) {
      drop(kv.second);
      kv.second->asked = 0;
    }
  }
  if (!enough()) Snap::release();  // fertige Seitenbilder fürs Wischen
  if (!enough()) drop(keep);       // das alte Bild dieser Kachel
  return enough();
}

// ---------------- Antworten ----------------
static void answered(Pic *p, uint32_t rev) {
  p->got = stampNow();
  p->asked = rev;
  p->again = false;
}

static void failed(Pic *p, uint32_t rev, const String &err) {
  answered(p, rev);
  if (p->fails < 250) p->fails++;
  p->err = err;
  // Bild gehört zu einem alten Wert oder kommt schon länger nicht mehr: nicht so tun, als wäre es aktuell
  if (p->shown != rev || p->fails >= 3) drop(p);
  showAll(p);
}

static void setImage(Pic *p, uint32_t rev, uint8_t *data, int w, int h, bool alpha, const String &tag) {
  uint8_t *old = p->data;
  memset(&p->dsc, 0, sizeof(p->dsc));
  p->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  p->dsc.header.cf = alpha ? LV_COLOR_FORMAT_RGB565A8 : LV_COLOR_FORMAT_RGB565;
  p->dsc.header.w = w;
  p->dsc.header.h = h;
  p->dsc.header.stride = w * 2;
  p->dsc.data = data;
  p->dsc.data_size = (size_t)w * h * (alpha ? 3 : 2);
  p->data = data;
  p->tag = tag;
  p->err = "";
  p->fails = 0;
  p->shown = rev;
  answered(p, rev);
  showAll(p);
  heap_caps_free(old);
}

void imageMessage(JsonDocument &d) {
  if (d["new"] | false) {
    String id = d["id"] | "";
    for (auto &kv : pics)
      if (kv.second->id == id) kv.second->again = true;
    return;
  }
  if (!ask.n || (d["n"] | 0) != ask.n) return;
  Pic *p = ask.p;
  ask.n = 0;
  if (d["error"].is<const char *>()) return failed(p, ask.rev, d["error"].as<const char *>());
  answered(p, ask.rev);
  p->fails = 0;
  p->err = "";
  if (d["same"] | false) { p->shown = ask.rev; return; }
  drop(p);                         // none: Datenpunkt ist leer
  showAll(p);
}

// Anfang einer Übertragung: erwarten wir das, und passt es in den Speicher?
String imageExpect(int n, size_t len) {
  if (!ask.n || n != ask.n) return "nicht mehr gebraucht";
  if (len < 16 || len > (size_t)SCREEN_W * SCREEN_H * 3) return "Größe passt nicht";
  ask.at = stampNow();
  // JPEG: zusätzlich das entpackte Bild
  if (!room(len + (size_t)ask.p->w * ask.p->h * 2, ask.p)) return "zu wenig Speicher auf dem Panel";
  return "";
}

static size_t jpgIn(JDEC *jd, uint8_t *b, size_t n) {
  (void)jd;
  n = min(n, job.len - job.pos);
  if (b) memcpy(b, job.jpg + job.pos, n);
  job.pos += n;
  return n;
}

static int jpgOut(JDEC *, void *bmp, JRECT *r) {
  const uint8_t *px = (const uint8_t *)bmp;
  for (int y = r->top; y <= r->bottom; y++)
    for (int x = r->left; x <= r->right; x++, px += 3)
      if (x < job.w && y < job.h) job.out[(size_t)y * job.w + x] = ((px[2] >> 3) << 11) | ((px[1] >> 2) << 5) | (px[0] >> 3);
  return 1;
}

static void jpgTask(void *) {
  static const size_t POOL = 16 * 1024;
  uint8_t *pool = (uint8_t *)heap_caps_malloc(POOL, MALLOC_CAP_SPIRAM);
  bool ok = false;
  if (pool) {
    JDEC jd;
    ok = jd_prepare(&jd, jpgIn, pool, POOL, nullptr) == JDR_OK && jd.width == job.w && jd.height == job.h &&
         jd_decomp(&jd, jpgOut, 0) == JDR_OK;
    heap_caps_free(pool);
  }
  job.state = ok ? 2 : 3;
  vTaskDelete(nullptr);
}

// Übertragung fertig; übernimmt buf
bool imageDeliver(int n, int w, int h, const String &cf, const String &tag, uint8_t *buf, size_t len) {
  Pic *p = ask.p;
  const bool alpha = cf == "565a8", jpg = cf == "jpg";
  if (!ask.n || n != ask.n || job.state || w < 1 || h < 1 || w > p->w || h > p->h ||
      (!jpg && len != (size_t)w * h * (alpha ? 3 : 2))) {
    heap_caps_free(buf);
    return false;
  }
  if (!jpg) {
    ask.n = 0;
    setImage(p, ask.rev, buf, w, h, alpha, tag);
    return true;
  }
  job.out = (uint16_t *)heap_caps_malloc((size_t)w * h * 2, MALLOC_CAP_SPIRAM);
  if (!job.out) { heap_caps_free(buf); return false; }
  job.p = p;
  job.jpg = buf;
  job.len = len;
  job.pos = 0;
  job.w = w;
  job.h = h;
  job.rev = ask.rev;
  job.tag = tag;
  job.state = 1;
  if (xTaskCreatePinnedToCore(jpgTask, "kachelbild", 6144, nullptr, 1, nullptr, 0) != pdPASS) job.state = 3;
  return true;
}

static void finishJob() {
  ask.n = 0;
  heap_caps_free(job.jpg);
  if (job.state == 2) {
    setImage(job.p, job.rev, (uint8_t *)job.out, job.w, job.h, false, job.tag);
  } else {
    heap_caps_free(job.out);
    failed(job.p, job.rev, "Bild nicht lesbar");
  }
  job.jpg = nullptr;
  job.out = nullptr;
  job.p = nullptr;
  job.state = 0;
}

// ---------------- Ablauf ----------------
static bool due(Tile &t, Pic *p) {
  if (!Values::get(p->id, "").length()) {   // leer: ein altes Bild verschwindet
    if (p->data) drop(p);
    p->err = "";
    return false;
  }
  if (p->asked != p->rev) return true;
  uint32_t age = millis() - p->got;
  if (p->fails) return age > min((uint32_t)p->fails * 30000, (uint32_t)300000);
  if (p->again && age > AGAIN_MS) return true;
  uint32_t every = (uint32_t)max(t.cfg["every"] | 0.0, 0.0);
  return every && age > max(every, (uint32_t)5) * 1000;
}

static void request(Pic *p) {
  ask.n = ++askNo;
  ask.p = p;
  ask.at = stampNow();
  ask.rev = p->rev;
  JsonDocument d;
  d["t"] = "imgq";
  d["n"] = ask.n;
  d["id"] = p->id;
  d["w"] = p->w;
  d["h"] = p->h;
  d["fit"] = p->cover ? "cover" : "contain";
  if (p->data) d["tag"] = p->tag;
  if (!Link::toAdapter(d)) ask.n = 0;
}

void imageTick() {
  static uint32_t last = 0, lastShow = 0;
  if (job.state > 1) finishJob();
  if (pics.empty() || millis() - last < 100) return;
  last = millis();
  if (millis() - lastShow >= 500) {
    lastShow = millis();
    for (auto &t : tiles)          // Hinweistexte (Verbindung, Adapter)
      if (t.type == T_IMAGE && picOf(t) && !picOf(t)->data) show(t);
    for (auto it = pics.begin(); it != pics.end();) {   // nach einer Layout-Änderung nicht mehr gebraucht
      Pic *p = it->second;
      bool used = (ask.n && ask.p == p) || job.p == p;
      for (auto &t : tiles) used |= t.type == T_IMAGE && t.pic == it->first;
      if (used) { ++it; continue; }
      drop(p);
      delete p;
      it = pics.erase(it);
    }
  }
  if (ask.n && !job.state) {
    if (!Link::adapterConnected()) ask.n = 0;
    else if (millis() - ask.at > ANSWER_MS) { ask.n = 0; failed(ask.p, ask.rev, "Adapter antwortet nicht"); }
  }
  if (ask.n || job.state || !Store::images() || sleepLevel() || swiping()) return;   // Übertragungen halten die Anzeige kurz an
  for (auto &t : tiles)
    if (t.type == T_IMAGE && onScreen(t)) {
      Pic *p = picOf(t);
      if (p && due(t, p)) return request(p);
    }
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < RESERVE_AHEAD) return;
  for (auto &t : tiles)            // andere Seiten: nur das erste Laden
    if (t.type == T_IMAGE) {
      Pic *p = picOf(t);
      if (p && !p->data && !p->fails && p->asked != p->rev && due(t, p)) return request(p);
    }
}

}  // namespace Gui
