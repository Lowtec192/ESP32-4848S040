// Kacheln: Aufbau, Aktualisierung, Bedienung
#include "Gui.h"
#include "GuiInternal.h"
#include "config.h"
#include "Board.h"
#include "Settings.h"
#include "Layout.h"
#include "Values.h"
#include "Icons.h"
#include "Sd.h"
#include "History.h"
#include "Store.h"
#include "Snap.h"
#include <algorithm>
#include <time.h>
#include <map>

namespace Gui {

std::vector<Tile> tiles;
static lv_style_t stTile, stTilePr, stTileOn, stBtn, stBtnPr;

// ---------------- Hilfen ----------------
const char *iconGlyph(const char *name) {
  if (!name || !*name) return "";
  int lo = 0, hi = (int)ICON_COUNT - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    int c = strcmp(name, ICONS[mid].name);
    if (c == 0) return ICONS[mid].glyph;
    if (c < 0) hi = mid - 1; else lo = mid + 1;
  }
  return "";
}

uint32_t parseColor(const char *s, uint32_t def) {
  if (!s || s[0] != '#' || strlen(s) != 7) return def;
  return strtoul(s + 1, nullptr, 16);
}

lv_obj_t *mkLabel(lv_obj_t *parent, const lv_font_t *font, const char *txt) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, txt);
  return l;
}

// Icon aus der Schrift oder eigenes Bild ("u:name")
lv_obj_t *mkIcon(lv_obj_t *parent, const char *name, bool big) {
  const lv_image_dsc_t *img = Assets::icon(name);
  if (img) {
    lv_obj_t *i = lv_image_create(parent);
    lv_image_set_src(i, img);
    lv_obj_set_style_image_recolor_opa(i, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor(i, lv_color_hex(th.text), 0);
    if (!big) {
      lv_image_set_scale(i, 256 * 24 / ICON_PX);
      lv_obj_set_size(i, 24, 24);
      lv_image_set_inner_align(i, LV_IMAGE_ALIGN_CENTER);
    }
    return i;
  }
  return mkLabel(parent, big ? &font_icon_40 : &font_icon_24, iconGlyph(name));
}

void setIconColor(lv_obj_t *icon, uint32_t color) {
  if (!icon) return;
  if (lv_obj_check_type(icon, &lv_image_class)) lv_obj_set_style_image_recolor(icon, lv_color_hex(color), 0);
  else lv_obj_set_style_text_color(icon, lv_color_hex(color), 0);
}

String numToSend(double d) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%.2f", d);
  String s = buf;
  while (s.endsWith("0")) s.remove(s.length() - 1);
  if (s.endsWith(".")) s.remove(s.length() - 1);
  return s;
}

static SetHandler *setHandlerPtr = nullptr;
void setSetHandler(SetHandler *h) { setHandlerPtr = h; }

void emitSet(const String &id, const String &val) {
  if (!id.length()) return;
  Values::set(id, val);   // sofort anzeigen, Adapter bestätigt später
  if (setHandlerPtr && *setHandlerPtr) (*setHandlerPtr)(id, val);
}

void emitOnly(const String &id, const String &val) {
  if (id.length() && setHandlerPtr && *setHandlerPtr) (*setHandlerPtr)(id, val);
}

void runActions(const char *actions) {
  if (!actions) return;
  String a = actions;
  a.replace("\r", "");
  a.replace(';', '\n');
  int pos = 0;
  while (pos < (int)a.length()) {
    int nl = a.indexOf('\n', pos);
    if (nl < 0) nl = a.length();
    String line = a.substring(pos, nl);
    pos = nl + 1;
    line.trim();
    int eq = line.indexOf('=');
    if (eq <= 0) continue;
    String k = line.substring(0, eq), v = line.substring(eq + 1);
    k.trim();
    v.trim();
    if (k == "page") showPage(v.toInt() - 1);
    else emitSet(k, v);
  }
}

void feedback() {
  if (settings.clickSound) Board::beep(4000, 12);
}

static bool hasNonAscii(const String &s) {
  for (size_t i = 0; i < s.length(); i++)
    if ((uint8_t)s[i] > 0x7E) return true;
  return false;
}

// Schriftgröße der Beschriftung: s/m/l
static const lv_font_t *labelFont(JsonObject c, const lv_font_t *def) {
  const char *s = c["labelSize"] | "";
  if (!strcmp(s, "s")) return &font_text_16;
  if (!strcmp(s, "m")) return &font_text_20;
  if (!strcmp(s, "l")) return &font_text_28;
  return def;
}

// Schriftgröße des Werts: s/m/l/xl, große Ziffernschriften nur für Zahlen
static const lv_font_t *valueFont(JsonObject c, const String &txt, bool numeric, const lv_font_t *def) {
  const char *s = c["valueSize"] | "";
  bool ascii = !hasNonAscii(txt);
  if (!strcmp(s, "s")) return &font_text_20;
  if (!strcmp(s, "m")) return &font_text_28;
  if (!strcmp(s, "l")) return ascii ? &font_num_48 : &font_text_28;
  if (!strcmp(s, "xl")) return ascii ? &font_num_96 : &font_text_28;
  if (def == &font_num_48 && !ascii) return &font_text_28;
  return def;
}

// ---------------- Schrift an die Kachelbreite anpassen ----------------
static int textWidth(const lv_font_t *f, const char *s) {
  uint32_t cps[65];
  int n = 0;
  for (const uint8_t *p = (const uint8_t *)s; *p && n < 64;) {   // UTF-8 -> Codepoints
    uint32_t c = *p++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3F >> more;
    while (more-- && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
    cps[n++] = c;
  }
  cps[n] = 0;
  int w = 0;
  for (int i = 0; i < n; i++) w += lv_font_get_glyph_width(f, cps[i], cps[i + 1]);
  return w;
}

// Text setzen, Schrift so weit verkleinern, bis er in maxW passt (kleinste: 16). Eine im Designer
// gewählte Größe (fixed) bleibt. Liefert false, wenn der Text auch in der kleinsten Schrift zu breit ist.
static bool setFit(lv_obj_t *l, const char *txt, const lv_font_t *want, int maxW, bool fixed) {
  static const lv_font_t *const STEPS[] = {&font_num_96, &font_num_48, &font_text_28, &font_text_20, &font_text_16};
  const lv_font_t *f = want;
  bool ok = textWidth(f, txt) <= maxW;
  if (!fixed) {
    bool below = false;
    for (const lv_font_t *s : STEPS) {
      if (ok) break;
      if (below) { f = s; ok = textWidth(f, txt) <= maxW; }
      if (s == want) below = true;
    }
  }
  lv_obj_set_style_text_font(l, f, 0);
  lv_label_set_text(l, txt);
  return ok;
}
static bool fixedSize(JsonObject c) { return strlen(c["valueSize"] | "") > 0; }
static void setShown(lv_obj_t *o, bool on) {
  if (!o) return;
  if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// Wert oben rechts neben dem Icon (Regler, Rollladen): reicht der Platz nicht, weicht das Icon
static void setTopValue(Tile &t, const char *txt, int rightPad) {
  const lv_font_t *want = valueFont(t.cfg, txt, true, t.h >= 2 ? &font_text_28 : &font_text_20);
  if (!t.narrow) { lv_label_set_text(t.value, txt); return; }
  bool ok = setFit(t.value, txt, want, t.pxW - 20 - rightPad - 26, fixedSize(t.cfg));
  if (!ok) setFit(t.value, txt, want, t.pxW - 20 - rightPad, fixedSize(t.cfg));
  setShown(t.icon, ok);
}

void clockTile(Tile &t, const char *hm, const char *date, const char *shortDate) {
  if (!t.narrow && t.w > 1) {
    lv_label_set_text(t.value, hm);
    lv_label_set_text(t.sub, date);
    return;
  }
  int in = t.pxW - 12;
  setFit(t.value, hm, valueFont(t.cfg, hm, true, t.pxH >= 90 ? &font_num_48 : &font_text_28), in, fixedSize(t.cfg));
  const lv_font_t *df = labelFont(t.cfg, &font_text_20);
  bool fixed = strlen(t.cfg["labelSize"] | "") > 0;
  if (!setFit(t.sub, date, df, in, fixed)) setFit(t.sub, shortDate, df, in, fixed);
}

// ---------------- Farbkreis ----------------
// Farbton rundherum (Rot oben, im Uhrzeigersinn), Sättigung nach außen, Mitte weiß.
// Das Bild wird je Durchmesser einmal im PSRAM erzeugt (ARGB8888, Rand geglättet).
struct WheelImg { int d; uint32_t *px; lv_image_dsc_t dsc; };
static WheelImg wheels[8];

const lv_image_dsc_t *wheelImage(int d) {
  for (auto &w : wheels)
    if (w.px && w.d == d) return &w.dsc;
  WheelImg *slot = nullptr;
  for (auto &w : wheels)
    if (!w.px) { slot = &w; break; }
  if (!slot) {   // alle belegt (sehr viele Größen): nächstgrößten nehmen, Bilder sind evtl. noch in Gebrauch
    WheelImg *best = &wheels[0];
    for (auto &w : wheels)
      if (abs(w.d - d) < abs(best->d - d)) best = &w;
    return &best->dsc;
  }
  uint32_t *px = (uint32_t *)heap_caps_malloc((size_t)d * d * 4, MALLOC_CAP_SPIRAM);
  if (!px) return nullptr;
  float c = (d - 1) / 2.0f, R = d / 2.0f - 1;
  for (int y = 0; y < d; y++)
    for (int x = 0; x < d; x++) {
      float dx = x - c, dy = y - c, r = sqrtf(dx * dx + dy * dy);
      float a = R + 0.5f - r;
      if (a <= 0) { px[y * d + x] = 0; continue; }
      if (a > 1) a = 1;
      float h = atan2f(dx, -dy) * 57.29578f;
      if (h < 0) h += 360;
      uint32_t rgb = hsv2rgb(h >= 360 ? 0 : h, r >= R ? 1 : r / R, 1);
      px[y * d + x] = ((uint32_t)(a * 255) << 24) | rgb;
    }
  slot->d = d;
  slot->px = px;
  memset(&slot->dsc, 0, sizeof(slot->dsc));
  slot->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  slot->dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
  slot->dsc.header.w = d;
  slot->dsc.header.h = d;
  slot->dsc.header.stride = d * 4;
  slot->dsc.data = (const uint8_t *)px;
  slot->dsc.data_size = (uint32_t)d * d * 4;
  return &slot->dsc;
}

// Helligkeit als Prozent anzeigen, egal welcher Bereich (z. B. WLED 0..255)
static void wheelBriLabel(Tile &t, double v) {
  double mn = t.cfg["min"] | 0.0, mx = t.cfg["max"] | 100.0;
  int pct = mx > mn ? (int)lround((v - mn) * 100.0 / (mx - mn)) : 0;
  lv_label_set_text_fmt(t.value, "%d %%", constrain(pct, 0, 100));
}

// Markierung (mark) auf dem Kreis (img) zu Farbton/Sättigung setzen
void wheelPlace(lv_obj_t *img, lv_obj_t *mark, float h, float s) {
  if (!img || !mark) return;
  // Werte aus den gesetzten Stilen (gelten schon vor dem ersten Layout-Durchlauf)
  int d = lv_obj_get_style_width(img, LV_PART_MAIN);
  float R = d / 2.0f - 1, rad = h / 57.29578f;
  int mx = lv_obj_get_style_x(img, LV_PART_MAIN) + d / 2 + (int)lroundf(sinf(rad) * s * R);
  int my = lv_obj_get_style_y(img, LV_PART_MAIN) + d / 2 - (int)lroundf(cosf(rad) * s * R);
  int ms = lv_obj_get_style_width(mark, LV_PART_MAIN);
  lv_obj_set_pos(mark, mx - ms / 2, my - ms / 2);
  lv_obj_set_style_bg_color(mark, lv_color_hex(hsv2rgb(h >= 360 ? 0 : h, s, 1)), 0);
}

// Berührpunkt auf dem Kreis -> Farbton/Sättigung
void wheelHit(lv_obj_t *img, float &h, float &s) {
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  lv_area_t a;
  lv_obj_get_coords(img, &a);
  int d = lv_area_get_width(&a);
  float R = d / 2.0f - 1, dx = p.x - (a.x1 + d / 2.0f), dy = p.y - (a.y1 + d / 2.0f);
  float r = sqrtf(dx * dx + dy * dy);
  h = atan2f(dx, -dy) * 57.29578f;
  if (h < 0) h += 360;
  s = r >= R ? 1 : r / R;
}

// Farbe senden: beim Ziehen höchstens alle 300 ms, mit force immer
void wheelSend(const String &id, float h, float s, bool force) {
  static uint32_t lastSend = 0;
  if (!force && millis() - lastSend < 300) return;
  lastSend = millis();
  char hex[8];
  snprintf(hex, sizeof(hex), "#%06lx", (unsigned long)hsv2rgb(h >= 360 ? 0 : h, s, 1));
  emitSet(id, hex);
}

// Markierung erzeugen (weißer Ring mit Schatten, Füllung = gewählte Farbe)
lv_obj_t *wheelMarker(lv_obj_t *parent, int size) {
  lv_obj_t *m = lv_obj_create(parent);
  lv_obj_remove_style_all(m);
  lv_obj_set_size(m, size, size);
  lv_obj_set_style_radius(m, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(m, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_border_width(m, 3, 0);
  lv_obj_set_style_border_color(m, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_shadow_width(m, 8, 0);
  lv_obj_set_style_shadow_opa(m, 140, 0);
  lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICKABLE);
  return m;
}

bool wheelIsOn(Tile &t) {
  if (!t.power.length()) return true;
  String raw = Values::get(t.power, "");
  const char *onV = t.cfg["powerOn"] | "";
  return *onV ? raw == onV : Values::isTrue(raw);
}

static void wheelMark(Tile &t, float h, float s) { wheelPlace(t.ctrl, t.sub, h, s); }

static void wheelShow(Tile &t, uint32_t rgb) {
  float h, s;
  rgb2hs(rgb, h, s);
  wheelMark(t, h, s);
}

// ---------------- Farben und Sperre ----------------
static float luminance(uint32_t c) {
  float l = 0;
  static const float W[3] = {0.2126f, 0.7152f, 0.0722f};
  for (int i = 0; i < 3; i++) {
    float v = ((c >> (16 - 8 * i)) & 255) / 255.0f;
    l += W[i] * (v <= 0.03928f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f));
  }
  return l;
}
static float contrast(uint32_t a, uint32_t b) {
  float x = luminance(a), y = luminance(b);
  return (max(x, y) + 0.05f) / (min(x, y) + 0.05f);
}

// Farben einer Kachel festlegen. Wäre die normale Schrift auf der eigenen Hintergrundfarbe kaum lesbar,
// wird sie dunkel bzw. hell (der Designer rechnet genauso, tileColors() in app.js).
static void tileColors(Tile &t) {
  JsonObject c = t.cfg;
  t.txt = th.text;
  const char *bg = c["color"] | "";
  if (*bg && th.tileOpa >= 128) {
    uint32_t b = parseColor(bg, th.tile);
    if (contrast(th.text, b) < 2.6f) {
      uint32_t alt = th.light ? 0xe8eaed : 0x14181d;
      if (contrast(alt, b) > contrast(th.text, b)) t.txt = alt;
    }
  }
  t.txt = parseColor(c["textColor"] | "", t.txt);
  t.iconOwn = c["iconColor"].is<const char *>();
  t.iconCol = parseColor(c["iconColor"] | "", t.txt);
  t.iconOffCol = parseColor(c["iconOffColor"] | "", t.iconCol);
}

static bool locked(Tile &t) {
  if (!t.lock.length()) return false;
  String raw = Values::get(t.lock, "");
  const char *v = t.cfg["lockValue"] | "";
  return raw.length() && (*v ? raw == v : Values::isTrue(raw));
}

// gesperrt: Kachel verblasst, eine durchsichtige Abdeckung fängt alle Berührungen ab (Blättern geht weiter)
static void refreshLock(Tile &t) {
  bool on = locked(t);
  if (on == (t.lockBox != nullptr)) return;
  Snap::dirty(pageOf(t.obj));
  if (!on) {
    lv_obj_delete(t.lockBox);
    t.lockBox = nullptr;
    return;
  }
  t.lockBox = lv_obj_create(t.obj);
  lv_obj_remove_style_all(t.lockBox);
  lv_obj_add_flag(t.lockBox, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(t.lockBox, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(t.lockBox, t.pxW, t.pxH);
  lv_obj_set_pos(t.lockBox, -10, -10);   // über den Innenabstand der Kachel hinaus
  lv_obj_set_style_radius(t.lockBox, 14, 0);
  lv_obj_set_style_bg_color(t.lockBox, lv_color_hex(th.bg), 0);
  lv_obj_set_style_bg_opa(t.lockBox, 165, 0);
  lv_obj_t *ic = mkLabel(t.lockBox, &font_icon_24, iconGlyph("lock"));
  lv_obj_set_style_text_color(ic, lv_color_hex(th.text), 0);
  lv_obj_set_style_text_opa(ic, 200, 0);
  lv_obj_align(ic, LV_ALIGN_BOTTOM_RIGHT, -8, -8);
  lv_obj_add_event_cb(t.lockBox, [](lv_event_t *) { toast("Kachel ist gesperrt"); }, LV_EVENT_SHORT_CLICKED, nullptr);
}

static void setChecked(Tile &t, bool on) {
  if (on) lv_obj_add_state(t.obj, LV_STATE_CHECKED); else lv_obj_remove_state(t.obj, LV_STATE_CHECKED);
  setIconColor(t.icon, on ? (t.iconOwn ? t.iconCol : th.onText) : t.iconOffCol);
  if (t.iconOff) {   // eigenes Icon je Zustand: „an“ = icon, „aus“ = iconOff
    setIconColor(t.iconOff, t.iconOffCol);
    if (t.icon) {
      if (on) lv_obj_remove_flag(t.icon, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(t.icon, LV_OBJ_FLAG_HIDDEN);
    }
    if (on) lv_obj_add_flag(t.iconOff, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(t.iconOff, LV_OBJ_FLAG_HIDDEN);
  }
}

// ---------------- Verlaufsdiagramme ----------------
// 96 Punkte je Diagramm im RAM. Mit SD-Karte wird jeder Verlauf zusätzlich unter
// /wandpanel/verlauf/<hash>.bin gespeichert und übersteht so Neustarts; die Zeit ohne
// Aufzeichnung erscheint danach als Lücke.
static const int CHART_PTS = 96;
struct Hist {
  float v[CHART_PTS];
  int n = 0, head = 0;              // Ringpuffer
  uint32_t interval = 225, last = 0;  // Sekunden
  int64_t epoch = 0;                // Uhrzeit des letzten Punkts (0 = unbekannt)
  bool gapPending = false;          // nach dem Laden: Lücke eintragen, sobald die Uhrzeit stimmt
};
static std::map<String, Hist> hist;   // überlebt den Neuaufbau der Oberfläche

struct HistFile {
  uint32_t magic;
  uint32_t interval;
  int32_t n, head;
  int64_t epoch;
  char key[120];
  float v[CHART_PTS];
};
static const uint32_t HIST_MAGIC = 0x31485057;   // "WPH1"

static String histKey(Tile &t, size_t line) {
  return t.lines[line].state + "|" + String((int)(t.cfg["hours"] | 6));
}

static String histPath(const String &key) {
  uint32_t h = 2166136261u;   // FNV-1a
  for (char ch : key) { h ^= (uint8_t)ch; h *= 16777619u; }
  char p[64];
  snprintf(p, sizeof(p), SD_HIST "/%08lx.bin", (unsigned long)h);
  return p;
}

static int64_t nowEpoch() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (int64_t)t : 0;
}

static void histLoad(const String &key, Hist &h) {
  if (!Sd::mounted()) return;
  String path = histPath(key);
  if (!Sd::fs().exists(path)) return;
  File f = Sd::fs().open(path, FILE_READ);
  HistFile hf;
  bool good = f && f.read((uint8_t *)&hf, sizeof(hf)) == sizeof(hf);
  f.close();
  if (!good || hf.magic != HIST_MAGIC || key != String(hf.key) || hf.n < 0 || hf.n > CHART_PTS ||
      hf.head < 0 || hf.head >= CHART_PTS) return;
  memcpy(h.v, hf.v, sizeof(h.v));
  h.n = hf.n;
  h.head = hf.head;
  h.epoch = hf.epoch;
  h.gapPending = hf.epoch > 0;
  h.last = millis() / 1000;
}

static void histSave(const String &key, Hist &h) {
  if (!Sd::mounted()) return;
  static bool dirOk = false;
  if (!dirOk) dirOk = Sd::mkdirs(Sd::fs(), SD_HIST);
  HistFile hf;
  memset(&hf, 0, sizeof(hf));
  hf.magic = HIST_MAGIC;
  hf.interval = h.interval;
  hf.n = h.n;
  hf.head = h.head;
  hf.epoch = h.epoch;
  strlcpy(hf.key, key.c_str(), sizeof(hf.key));
  memcpy(hf.v, h.v, sizeof(hf.v));
  File f = Sd::fs().open(histPath(key), FILE_WRITE);
  if (!f) { Sd::lost(); dirOk = false; return; }
  if (f.write((uint8_t *)&hf, sizeof(hf)) != sizeof(hf)) Sd::lost();
  f.close();
}

static void histPush(Hist &h, float v) {
  h.v[h.head] = v;
  h.head = (h.head + 1) % CHART_PTS;
  if (h.n < CHART_PTS) h.n++;
}

static Hist &histGet(const String &key) {
  auto it = hist.find(key);
  if (it == hist.end()) {
    it = hist.emplace(key, Hist()).first;
    histLoad(key, it->second);
  }
  return it->second;
}

// ---- Datenquelle für Kachel und Fenster ----
// Bevorzugt die feinere Quelle: der RAM-Verlauf (96 Punkte über den eingestellten Zeitraum)
// oder die 5-Minuten-Aufzeichnung auf der SD-Karte (30 Tage) bzw. im ioBroker-Adapter (ein Jahr und länger).
static const float ZOOM_STEPS[] = {1, 3, 6, 12, 24, 72, 168, 720, 2160, 8760};

float chartCfgHours(Tile &t) { return (float)(t.cfg["hours"] | 6); }
float chartHours(Tile &t) { return t.zoomH > 0 ? t.zoomH : chartCfgHours(t); }

float chartMaxHours(Tile &t) {
  if (Store::history()) return 8760.0f;
  for (auto &l : t.lines)
    if (History::available(l.state)) return 720.0f;
  return chartCfgHours(t);
}

bool chartHasState(Tile &t, const String &state) {
  for (auto &l : t.lines)
    if (l.state == state) return true;
  return false;
}

String chartLineName(Tile &t, size_t line) {
  if (line >= t.lines.size()) return "";
  if (t.lines[line].name.length()) return t.lines[line].name;
  if (t.lines.size() == 1) return t.cfg["label"] | "";
  return "Linie " + String(line + 1);
}

// Legenden-Eintrag: farbiger Punkt und Text (Breite fest, Text wird gekürzt)
void chartLegendItem(lv_obj_t *parent, uint32_t color, lv_obj_t **label, int width) {
  lv_obj_t *it = lv_obj_create(parent);
  lv_obj_remove_style_all(it);
  lv_obj_set_size(it, width, 20);
  lv_obj_remove_flag(it, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(it, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *dot = lv_obj_create(it);
  lv_obj_remove_style_all(dot);
  lv_obj_set_size(dot, 10, 10);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  lv_obj_align(dot, LV_ALIGN_LEFT_MID, 0, 0);
  *label = mkLabel(it, &font_text_16, "");
  lv_obj_set_width(*label, width - 16);
  lv_label_set_long_mode(*label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(*label, LV_ALIGN_LEFT_MID, 16, 0);
}

float chartZoomStep(Tile &t, float cur, int dir) {
  // dir +1: kürzerer Zeitraum (hineinzoomen), -1: längerer
  float mx = chartMaxHours(t);
  int n = sizeof(ZOOM_STEPS) / sizeof(ZOOM_STEPS[0]);
  if (dir > 0) {
    for (int i = n - 1; i >= 0; i--)
      if (ZOOM_STEPS[i] < cur - 0.01f) return ZOOM_STEPS[i];
    return cur;
  }
  for (int i = 0; i < n; i++)
    if (ZOOM_STEPS[i] > cur + 0.01f) return min(ZOOM_STEPS[i], mx);
  return min(cur, mx);
}

String chartRangeText(float h) {
  if (h >= 8760) return "1 Jahr";
  if (h >= 48) return String((int)lroundf(h / 24)) + " Tage";
  return String((int)lroundf(h)) + " h";
}

bool chartSeries(Tile &t, size_t line, float hours, int n, std::vector<float> &out) {
  out.clear();
  if (line >= t.lines.size()) return false;
  float cfgH = chartCfgHours(t);
  Hist &h = histGet(histKey(t, line));
  bool ramFine = hours <= cfgH + 0.01f && h.interval < History::SLOT_S;
  const String &state = t.lines[line].state;
  if (hours > 721 && Store::series(state, hours, n, out)) return true;   // so weit reicht die Karte nicht
  if (!ramFine && History::series(state, hours, n, out)) return true;
  // auch solange der RAM-Verlauf nach einem Neustart noch Lücken hat
  if ((!ramFine || (h.n < CHART_PTS && !Sd::mounted())) && Store::series(state, hours, n, out)) return true;
  // RAM-Verlauf: die letzten Punkte, die in den Zeitraum fallen
  out.clear();
  int k = hours >= cfgH ? h.n : min(h.n, (int)ceilf(hours * 3600 / max((uint32_t)1, h.interval)));
  int start = (h.head - k + CHART_PTS) % CHART_PTS;
  for (int i = 0; i < k; i++) out.push_back(h.v[(start + i) % CHART_PTS]);
  return k > 0;
}

// Skala einer Seite aus den Werten ihrer Linien (feste Grenzen aus min/max bzw. min2/max2)
static void chartAxis(lv_obj_t *chart, lv_chart_axis_t axis, JsonVariant cmin, JsonVariant cmax,
                      const std::vector<const std::vector<float> *> &vs, float mul, float out[2]) {
  float mn = 1e9, mx = -1e9;
  int valid = 0;
  for (auto *v : vs)
    for (float f : *v) {
      if (isnan(f)) continue;
      mn = min(mn, f);
      mx = max(mx, f);
      valid++;
    }
  if (cmin.is<float>()) mn = cmin;
  if (cmax.is<float>()) mx = cmax;
  if (!valid && !cmin.is<float>()) mn = 0;
  if (!valid && !cmax.is<float>()) mx = 1;
  if (mx - mn < 1.0f / mul) { mx += 0.5f; mn -= 0.5f; }
  float pad = (mx - mn) * 0.1f;
  out[0] = mn - pad;
  out[1] = mx + pad;
  lv_chart_set_axis_range(chart, axis, (int32_t)(out[0] * mul), (int32_t)(out[1] * mul));
}

int chartDraw(Tile &t, lv_obj_t *chart, float hours, int n, std::vector<std::vector<float>> &vals, float rng[2][2],
              bool *rightUsed) {
  size_t nl = t.lines.size();
  vals.resize(nl);
  float mul = powf(10, t.cfg["decimals"] | 1);
  size_t pts = 2;
  std::vector<const std::vector<float> *> left, right;
  for (size_t i = 0; i < nl; i++) {
    chartSeries(t, i, hours, n, vals[i]);
    pts = max(pts, vals[i].size());
    (t.lines[i].right ? right : left).push_back(&vals[i]);
  }
  float r[2][2];
  chartAxis(chart, LV_CHART_AXIS_PRIMARY_Y, t.cfg["min"], t.cfg["max"], left, mul, r[0]);
  if (right.size()) chartAxis(chart, LV_CHART_AXIS_SECONDARY_Y, t.cfg["min2"], t.cfg["max2"], right, mul, r[1]);
  else { r[1][0] = r[0][0]; r[1][1] = r[0][1]; }
  if (rng) memcpy(rng, r, sizeof(r));
  if (rightUsed) *rightUsed = !right.empty();
  if (lv_chart_get_point_count(chart) != pts) lv_chart_set_point_count(chart, pts);
  // je Linie rechtsbündig: neueste Werte rechts
  for (size_t li = 0; li < nl; li++) {
    lv_chart_series_t *ser = lv_chart_get_series_next(chart, nullptr);
    for (size_t k = 0; k < li && ser; k++) ser = lv_chart_get_series_next(chart, ser);
    if (!ser) break;
    const std::vector<float> &v = vals[li];
    for (uint32_t i = 0; i < pts; i++) {
      int k = (int)i - (int)(pts - v.size());
      float f = k < 0 ? NAN : v[k];
      lv_chart_set_series_value_by_id(chart, ser, i, isnan(f) ? LV_CHART_POINT_NONE : (int32_t)lroundf(f * mul));
    }
  }
  lv_chart_refresh(chart);
  return (int)pts;
}

static void refreshChart(Tile &t) {
  if (!t.ctrl) return;
  Snap::dirty(pageOf(t.obj));
  std::vector<std::vector<float>> vals;
  chartDraw(t, t.ctrl, chartHours(t), CHART_PTS, vals);
  if (t.label) {
    String l = t.cfg["label"] | "";
    if (t.zoomH > 0) l += (l.length() ? "  ·  " : "") + chartRangeText(t.zoomH);
    lv_label_set_text(t.label, l.c_str());
  }
}

void historyArrived(const String &state) {
  for (auto &t : tiles)
    if (t.type == T_CHART && (!state.length() || chartHasState(t, state))) refreshChart(t);
  if (state.length()) chartPopupRefresh(state);
}

void chartTileZoom(size_t i, float hours) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  t.zoomH = fabsf(hours - chartCfgHours(t)) < 0.01f ? 0 : hours;
  refreshChart(t);
}

// jede Sekunde: Werte für die feine Aufzeichnung auf der SD-Karte
void chartsSecond() {
  std::vector<String> done;
  for (auto &t : tiles) {
    if (t.type != T_CHART) continue;
    for (auto &l : t.lines) {
      if (std::find(done.begin(), done.end(), l.state) != done.end()) continue;
      done.push_back(l.state);
      double v;
      if (!Values::toNumber(Values::get(l.state, ""), v)) continue;
      if (History::sample(l.state, v)) {
        for (auto &u : tiles)
          if (u.type == T_CHART && chartHasState(u, l.state)) refreshChart(u);
        chartPopupRefresh(l.state);
      }
    }
  }
}

void pinchAt(int16_t x, int16_t y, int dir) {
  if (chartPopupZoom(dir)) return;
  for (size_t i = 0; i < tiles.size(); i++) {
    Tile &t = tiles[i];
    if (t.type != T_CHART || !t.obj || !lv_obj_is_visible(t.obj)) continue;
    lv_area_t a;
    lv_obj_get_coords(t.obj, &a);
    if (x < a.x1 || x > a.x2 || y < a.y1 || y > a.y2) continue;
    float cur = chartHours(t), next = chartZoomStep(t, cur, dir);
    if (next != cur) {
      chartTileZoom(i, next);
      feedback();
    }
    return;
  }
}

void tilesTick() {
  schedTick();
  uint32_t now = millis() / 1000;
  int64_t ep = nowEpoch();
  for (auto &t : tiles) {
    if (t.type != T_CHART) continue;
    for (size_t li = 0; li < t.lines.size(); li++) {
    String key = histKey(t, li);
    Hist &h = histGet(key);
    h.interval = max(1, (int)((t.cfg["hours"] | 6) * 3600 / CHART_PTS));
    if (h.gapPending) {
      if (ep) {
        // Zeit ohne Aufzeichnung (Panel aus) als Lücke eintragen
        int64_t missed = (ep - h.epoch) / h.interval;
        if (missed > 0) {
          for (int64_t i = 0; i < min(missed, (int64_t)CHART_PTS); i++) histPush(h, NAN);
          h.last = 0;
          h.n = max(h.n, 1);
        }
        h.gapPending = false;
        refreshChart(t);
      } else if (now < 120) {
        refreshChart(t);
        continue;   // auf die Uhrzeit warten, damit die Lücke an der richtigen Stelle landet
      } else {
        h.gapPending = false;
      }
    }
    double v;
    if (!Values::toNumber(Values::get(t.lines[li].state, ""), v)) continue;
    if (h.n == 0 || h.last == 0 || now - h.last >= h.interval) {
      histPush(h, v);
      h.last = now ? now : 1;
      h.epoch = ep;
      refreshChart(t);
      histSave(key, h);
    }
    }
  }
}

// ---------------- Aktualisieren ----------------
void refreshTile(Tile &t) {
  JsonObject c = t.cfg;
  if (t.type != T_ALARM && t.type != T_IMAGE) Snap::dirty(pageOf(t.obj));   // die beiden merken selbst, ob sich etwas ändert
  switch (t.type) {
    case T_VALUE: {
      String raw = Values::get(t.state, "");
      String txt = raw.length() ? formatTileValue(raw.c_str(), c["decimals"] | -1, c["unit"], c["map"]) : String("–");
      double d;
      bool numeric = Values::toNumber(raw, d) && !(c["map"].is<const char *>());
      setFit(t.value, txt.c_str(), valueFont(c, txt, numeric, (numeric && t.h >= 2) ? &font_num_48 : &font_text_28), t.pxW - 20,
             fixedSize(c));
      break;
    }
    case T_SWITCH: {
      String raw = Values::get(t.state, "");
      const char *onV = c["onValue"];
      bool on = onV ? raw == onV : Values::isTrue(raw);
      setChecked(t, on);
      String txt;
      if (!raw.length()) txt = "–";
      else if (c["map"].is<const char *>()) txt = formatTileValue(raw.c_str(), -1, nullptr, c["map"]);
      else txt = on ? "An" : "Aus";
      lv_label_set_text(t.value, txt.c_str());
      break;
    }
    case T_BUTTON:
    case T_SCENE: {
      if (t.fb.length()) {
        String raw = Values::get(t.fb, "");
        const char *fv = c["fbValue"];
        setChecked(t, (fv && *fv) ? raw == fv : Values::isTrue(raw));
      }
      break;
    }
    case T_ALARM: {
      AlarmView v = alarmView(t);
      if (v.brief && t.pxW < 150) v.text = v.brief;
      const bool flash = v.alarm && (millis() / 500) % 2;
      String sig = v.text + "|" + v.sub + "|" + v.icon + "|" + String(v.color) + (v.alarm ? flash ? "A" : "a" : v.wait ? "w" : "");
      if (sig == t.sig) break;   // wird alle 500 ms aufgerufen, nur bei Änderung neu zeichnen
      t.sig = sig;
      Snap::dirty(pageOf(t.obj));
      // Alarm: ganze Kachel rot, blinkend; Countdown: orange; sonst farbiges Icon auf normaler Kachel
      const bool fill = v.alarm || v.wait;
      const uint32_t bg = v.alarm ? (flash ? 0x7a1512 : 0xd32f2f) : 0xf0a030, fg = v.alarm ? 0xffffff : 0x14181d;
      const bool own = c["color"].is<const char *>();
      lv_obj_set_style_bg_color(t.obj, lv_color_hex(fill ? bg : own ? parseColor(c["color"], th.tile) : th.tile), 0);
      lv_obj_set_style_bg_opa(t.obj, fill ? LV_OPA_COVER : th.tileOpa, 0);
      lv_obj_set_style_text_color(t.obj, lv_color_hex(fill ? fg : t.txt), 0);
      lv_label_set_text(t.icon, iconGlyph(v.icon));
      lv_obj_set_style_text_color(t.icon, lv_color_hex(fill ? fg : v.color), 0);
      lv_label_set_text(t.sub, v.sub.c_str());
      lv_obj_set_style_text_color(t.sub, lv_color_hex(fill ? fg : v.subColor), 0);
      setFit(t.value, v.text.c_str(), valueFont(c, v.text, false, t.h >= 2 || t.pxW >= 300 ? &font_text_28 : &font_text_20), t.pxW - 20, fixedSize(c));
      break;
    }
    case T_THERMO: {
      int dec = c["decimals"] | 1;
      const char *unit = c["unit"] | "°C";
      String ist = Values::get(t.state, ""), soll = Values::get(t.target, "");
      if (t.narrow) {   // ohne Tasten, Antippen öffnet das Fenster; „°“ statt „ °C“ spart Platz
        if (!strncmp(unit, "°", 2)) unit = "°";
        bool off = thermoIsOff(t);
        String a = ist.length() ? formatTileValue(ist.c_str(), dec, unit, nullptr) : String("–");
        String b = off ? String("aus") : soll.length() ? formatTileValue(soll.c_str(), dec, unit, nullptr) : String("–");
        setShown(t.icon, setFit(t.value, a.c_str(), &font_text_20, t.pxW - 20 - 26, false));
        setFit(t.sub, b.c_str(), valueFont(c, b, true, &font_text_28), t.pxW - 20, fixedSize(c));
        lv_obj_set_style_text_color(t.sub, lv_color_hex(off ? t.txt : th.accent), 0);
        lv_obj_set_style_text_opa(t.sub, off ? 140 : 255, 0);
        break;
      }
      lv_label_set_text(t.value, ist.length() ? formatTileValue(ist.c_str(), dec, unit, nullptr).c_str() : "–");
      bool off = thermoIsOff(t);
      lv_label_set_text(t.sub, off ? "aus" : soll.length() ? formatTileValue(soll.c_str(), dec, unit, nullptr).c_str() : "–");
      lv_obj_set_style_text_color(t.sub, lv_color_hex(off ? t.txt : th.accent), 0);
      lv_obj_set_style_text_opa(t.sub, off ? 140 : 255, 0);
      if (t.extra) lv_label_set_text(t.extra, thermoModeLabel(t).c_str());
      break;
    }
    case T_SLIDER: {
      if (t.dragging) break;   // nicht gegen den Finger arbeiten
      String raw = Values::get(t.state, "");
      double v;
      bool ok = Values::toNumber(raw, v);
      if (ok) lv_slider_set_value(t.ctrl, (int32_t)lround(v * t.div), LV_ANIM_OFF);
      setTopValue(t, ok ? formatTileValue(raw.c_str(), c["decimals"] | -1, c["unit"], nullptr).c_str() : "–", 0);
      break;
    }
    case T_SHUTTER: {
      String raw = Values::get(t.state, "");
      double v;
      bool ok = Values::toNumber(raw, v);
      if (ok) {
        int open = constrain((int)lround(v), 0, 100);
        if (c["invert"] | false) open = 100 - open;   // Datenpunkt meldet "geschlossen in %"
        // Balken von oben: geschlossener Anteil
        lv_bar_set_start_value(t.ctrl, open, LV_ANIM_ON);
        lv_bar_set_value(t.ctrl, 100, LV_ANIM_OFF);
        String txt = open >= 100 ? String("offen") : open <= 0 ? String("zu") : String(open) + " %";
        setTopValue(t, txt.c_str(), 12);
      } else {
        setTopValue(t, "–", 12);
      }
      break;
    }
    case T_COLOR: {
      String col = Values::get(t.state, ""), ct = Values::get(t.ct, "");
      uint32_t rgb = 0;
      bool hasCol = col.length() >= 7 && col[0] == '#';
      if (hasCol) rgb = strtoul(col.c_str() + 1, nullptr, 16);
      else if (col.length() == 6) { rgb = strtoul(col.c_str(), nullptr, 16); hasCol = true; }
      double k;
      bool hasCt = Values::toNumber(ct, k);
      if (hasCt && (c["ctMired"] | false) && k > 0) k = 1000000.0 / k;
      if (hasCol) lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(rgb), 0);
      else if (hasCt) lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(k < 3500 ? 0xffb46b : k < 5000 ? 0xfff1e0 : 0xdce8ff), 0);
      String txt = hasCt && !hasCol ? String((int)k) + " K" : hasCol ? col : String("–");
      lv_label_set_text(t.value, txt.c_str());
      break;
    }
    case T_WHEEL: {
      if (t.power.length()) {   // aus: Kreis blass, Ein/Aus-Knopf zeigt den Zustand
        bool on = wheelIsOn(t);
        lv_obj_set_style_opa(t.ctrl, on ? LV_OPA_COVER : 90, 0);
        lv_obj_set_style_opa(t.sub, on ? LV_OPA_COVER : 90, 0);
        if (t.icon) {
          lv_obj_set_style_bg_color(t.icon, lv_color_hex(on ? th.accent : th.btn), 0);
          lv_obj_set_style_text_color(lv_obj_get_child(t.icon, 0), lv_color_hex(on ? th.onText : th.text), 0);
        }
      }
      if (t.dragging) break;
      String col = Values::get(t.state, "");
      const char *hx = col.c_str();
      if (*hx == '#') hx++;
      if (strlen(hx) >= 6) wheelShow(t, strtoul(hx, nullptr, 16));
      double b;
      if (t.extra && Values::toNumber(Values::get(t.target, ""), b)) {
        lv_slider_set_value(t.extra, (int32_t)lround(b), LV_ANIM_OFF);
        wheelBriLabel(t, b);
      }
      break;
    }
    case T_CHART: {
      int dec = c["decimals"] | 1;
      if (t.lines.size() <= 1) {
        String raw = Values::get(t.state, "");
        lv_label_set_text(t.value, raw.length() ? formatTileValue(raw.c_str(), dec, c["unit"], nullptr).c_str() : "–");
        break;
      }
      for (size_t i = 0; i < t.lines.size(); i++) {
        ChartLine &l = t.lines[i];
        if (!l.leg) continue;
        String raw = Values::get(l.state, "");
        String txt = chartLineName(t, i) + "  " +
                     (raw.length() ? formatTileValue(raw.c_str(), dec, l.unit.c_str(), nullptr) : String("–"));
        lv_label_set_text(l.leg, txt.c_str());
      }
      break;
    }
    case T_IMAGE: imageRefresh(t); break;
    case T_TIMER: timerRefresh(t); break;
    default:
      break;
  }
}

void onValue(const String &id, const String &val) {
  imageValue(id);
  for (auto &t : tiles)
    if (t.state == id || t.target == id || t.fb == id || t.ct == id || t.mode == id || t.power == id ||
        (t.type == T_CHART && chartHasState(t, id)) || alarmHas(t, id)) {
      if (t.type == T_ALARM) alarmValue(t, id);
      refreshTile(t);
      if (t.type == T_THERMO) thermoPopupRefresh(&t - &tiles[0]);
    }
  for (auto &t : tiles)
    if (t.lock == id) refreshLock(t);
  tilesTick();   // erster Wert sofort ins Diagramm
}

// ---------------- Thermostat: Betriebsart und Ein/Aus ----------------
std::vector<std::pair<String, String>> thermoModes(JsonObject c) {
  std::vector<std::pair<String, String>> v;
  String m = c["modes"] | "";
  if (!m.length()) m = "OFF=Aus;HEAT=Heizen;AUTO=Auto;ECO=Eco";
  m.replace("\n", ";");
  int pos = 0;
  while (pos < (int)m.length()) {
    int e = m.indexOf(';', pos);
    if (e < 0) e = m.length();
    String part = m.substring(pos, e);
    pos = e + 1;
    part.trim();
    if (!part.length()) continue;
    int eq = part.indexOf('=');
    String k = eq > 0 ? part.substring(0, eq) : part, l = eq > 0 ? part.substring(eq + 1) : part;
    k.trim();
    l.trim();
    v.push_back({k, l});
  }
  return v;
}

String thermoModeLabel(Tile &t) {
  if (t.power.length()) {
    String p = Values::get(t.power, "");
    const char *onV = t.cfg["powerOn"];
    bool on = (onV && *onV) ? p == onV : Values::isTrue(p);
    if (p.length() && !on) return "aus";
  }
  if (!t.mode.length()) return "an";
  String cur = Values::get(t.mode, "");
  if (!cur.length()) return "–";
  for (auto &m : thermoModes(t.cfg))
    if (m.first.equalsIgnoreCase(cur)) return m.second;
  return cur;
}

bool thermoIsOff(Tile &t) {
  if (t.power.length()) {
    String p = Values::get(t.power, "");
    const char *onV = t.cfg["powerOn"];
    bool on = (onV && *onV) ? p == onV : Values::isTrue(p);
    if (p.length() && !on) return true;
  }
  if (t.mode.length()) {
    String cur = Values::get(t.mode, "");
    if (cur.equalsIgnoreCase("off")) return true;
    for (auto &m : thermoModes(t.cfg))
      if (m.first.equalsIgnoreCase(cur) && m.second.equalsIgnoreCase("aus")) return true;
  }
  return false;
}

// ---------------- Bedienung ----------------
static void primaryAction(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  if (t.lockBox) return;   // inzwischen gesperrt, z. B. während der Rückfrage
  JsonObject c = t.cfg;
  switch (t.type) {
    case T_SWITCH: {
      String raw = Values::get(t.state, "");
      const char *onV = c["onValue"];
      bool on = onV ? raw == onV : Values::isTrue(raw);
      emitSet(t.state, on ? String(c["offValue"] | "false") : String(c["onValue"] | "true"));
      break;
    }
    case T_BUTTON: emitSet(t.state, String(c["value"] | "true")); break;
    case T_SCENE: runActions(c["actions"]); break;
    case T_GOTO: {
      int p = (c["page"] | 0) - 1;
      if (p < 0 || p >= pageCount()) { toast("Keine Seite ausgewählt"); break; }
      menuClose();                          // Kachel im Schnellmenü
      showPage(p, abs(p - page()) == 1);    // weiter entfernte Seiten ohne Durchblättern
      break;
    }
    case T_COLOR: openColorPicker(i); return;
    case T_WHEEL: openWheelPicker(i); return;
    case T_SHUTTER: if (t.target.length()) openPositionPicker(i); return;
    case T_THERMO: openThermoPicker(i); return;
    case T_CHART: openChartPicker(i); return;
    case T_ALARM: openAlarm(i); return;
    case T_TIMER: openTimerList(); return;
    default: return;
  }
  feedback();
}

static void tileEvent(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) {
    if (c["longAction"].is<const char *>() && strlen(c["longAction"])) {
      feedback();
      runActions(c["longAction"]);
    } else if (schedCapable(t.type) && !t.lockBox) {
      lv_indev_wait_release(lv_indev_active());   // kein Klick nach dem Loslassen
      openSchedule(i);
    }
    return;
  }
  if (t.type == T_SLIDER || (t.type == T_SHUTTER && !t.target.length()) || (t.type == T_WHEEL && t.w >= 2 && t.h >= 2 && !(c["popup"] | false)))
    return;   // nur fürs lange Drücken klickbar
  // kurzer Klick
  bool needsConfirm = (c["confirm"] | false) && (t.type == T_SWITCH || t.type == T_BUTTON || t.type == T_SCENE);
  if (needsConfirm) {
    String q = String(c["label"] | "Aktion") + "\nwirklich ausführen?";
    confirm(q, [i]() { primaryAction(i); });
  } else {
    primaryAction(i);
  }
}

void thermoStep(size_t i, int dir) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  if (t.lockBox) { toast("Kachel ist gesperrt"); return; }   // Fenster war noch offen
  JsonObject c = t.cfg;
  double step = c["step"] | 0.5, mn = c["min"] | 5.0, mx = c["max"] | 30.0, cur;
  if (!Values::toNumber(Values::get(t.target, ""), cur)) cur = c["default"] | 20.0;
  cur = round((cur + dir * step) / step) * step;
  cur = constrain(cur, mn, mx);
  feedback();
  emitSet(t.target, numToSend(cur));
}
static void thermoMinus(lv_event_t *e) { thermoStep((size_t)lv_event_get_user_data(e), -1); }
static void thermoPlus(lv_event_t *e) { thermoStep((size_t)lv_event_get_user_data(e), +1); }

static void sliderEvent(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  double v = lv_slider_get_value(t.ctrl) / t.div;
  double step = c["step"] | 1.0;
  if (step >= 1) v = round(v / step) * step;
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) t.dragging = true;
  String s = numToSend(v);
  setTopValue(t, formatTileValue(s.c_str(), c["decimals"] | -1, c["unit"], nullptr).c_str(), 0);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    t.dragging = false;
    if (t.lockBox) { refreshTile(t); return; }   // beim Ziehen gesperrt worden: alten Wert zeigen
    feedback();
    emitSet(t.state, s);
  }
}

// Farbkreis: Finger auf dem Kreis wählt Farbton (Winkel) und Sättigung (Abstand zur Mitte).
// Beim Ziehen wird höchstens alle 300 ms gesendet, beim Loslassen immer.
static void wheelEvent(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  lv_event_code_t code = lv_event_get_code(e);
  float h, sat;
  wheelHit(t.ctrl, h, sat);
  if (code == LV_EVENT_PRESSED) t.dragging = true;
  wheelMark(t, h, sat);
  bool end = code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST;
  wheelSend(t.state, h, sat, end);
  if (end) {
    t.dragging = false;
    feedback();
  }
}

// Ein/Aus (Datenpunkt "power", Werte powerOn/powerOff wie beim Thermostat)
void wheelPower(Tile &t, bool on) {
  feedback();
  emitSet(t.power, on ? String(t.cfg["powerOn"] | "true") : String(t.cfg["powerOff"] | "false"));
}

static void wheelPowerBtn(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= tiles.size()) return;
  wheelPower(tiles[i], !wheelIsOn(tiles[i]));
}

static void wheelBriEvent(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  lv_event_code_t code = lv_event_get_code(e);
  int v = lv_slider_get_value(t.extra);
  wheelBriLabel(t, v);
  if (code == LV_EVENT_PRESSED) t.dragging = true;
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    t.dragging = false;
    feedback();
    emitSet(t.target, String(v));
  }
}

static void shutterCmd(size_t i, int cmd) {   // 1 = auf, 0 = stopp, -1 = ab
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  bool inv = c["invert"] | false;
  feedback();
  if (cmd == 1) {
    if (c["up"].is<const char *>() && strlen(c["up"])) emitSet(c["up"].as<const char *>(), String(c["upValue"] | "true"));
    else if (t.target.length()) emitSet(t.target, inv ? "0" : "100");
  } else if (cmd == -1) {
    if (c["down"].is<const char *>() && strlen(c["down"])) emitSet(c["down"].as<const char *>(), String(c["downValue"] | "true"));
    else if (t.target.length()) emitSet(t.target, inv ? "100" : "0");
  } else {
    if (c["stop"].is<const char *>() && strlen(c["stop"])) emitSet(c["stop"].as<const char *>(), String(c["stopValue"] | "true"));
  }
}
static void shUp(lv_event_t *e) { shutterCmd((size_t)lv_event_get_user_data(e), 1); }
static void shStop(lv_event_t *e) { shutterCmd((size_t)lv_event_get_user_data(e), 0); }
static void shDown(lv_event_t *e) { shutterCmd((size_t)lv_event_get_user_data(e), -1); }

// ---------------- Stile ----------------
void initTileStyles() {
  lv_style_init(&stTile);
  lv_style_init(&stTilePr);
  lv_style_init(&stTileOn);
  lv_style_init(&stBtn);
  lv_style_init(&stBtnPr);
  applyThemeToStyles();
}

void applyThemeToStyles() {
  lv_style_set_bg_color(&stTile, lv_color_hex(th.tile));
  lv_style_set_bg_opa(&stTile, th.tileOpa);
  lv_style_set_radius(&stTile, 14);
  lv_style_set_pad_all(&stTile, 10);
  lv_style_set_text_color(&stTile, lv_color_hex(th.text));
  if (th.light) {
    lv_style_set_shadow_width(&stTile, 10);
    lv_style_set_shadow_opa(&stTile, 30);
    lv_style_set_shadow_offset_y(&stTile, 2);
  } else {
    lv_style_set_shadow_width(&stTile, 0);
  }
  // Gedrückt: heller und mit feinem Rand (auch auf Kacheln mit eigener Farbe), nicht verkleinert: Das Verkleinern kostet so viel wie mehrere ganze Bilder und ließ jeden
  // Wischer, der auf einer Kachel beginnt, erst einmal hängen
  lv_style_set_bg_color(&stTilePr, lv_color_hex(th.tilePr));
  lv_style_set_outline_width(&stTilePr, 2);
  lv_style_set_outline_pad(&stTilePr, -2);
  lv_style_set_outline_color(&stTilePr, lv_color_hex(th.text));
  lv_style_set_outline_opa(&stTilePr, 110);
  lv_style_set_bg_color(&stTileOn, lv_color_hex(th.accent));
  lv_style_set_bg_opa(&stTileOn, LV_OPA_COVER);
  lv_style_set_text_color(&stTileOn, lv_color_hex(th.onText));
  lv_style_set_bg_color(&stBtn, lv_color_hex(th.btn));
  lv_style_set_bg_opa(&stBtn, LV_OPA_COVER);
  lv_style_set_radius(&stBtn, 10);
  lv_style_set_text_color(&stBtn, lv_color_hex(th.text));
  lv_style_set_bg_color(&stBtnPr, lv_color_hex(th.accent));
  lv_style_set_text_color(&stBtnPr, lv_color_hex(th.onText));
}

static lv_obj_t *mkSmallBtn(lv_obj_t *parent, const char *icon, lv_event_cb_t cb, size_t idx) {
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_add_style(b, &stBtn, 0);
  lv_obj_add_style(b, &stBtnPr, LV_STATE_PRESSED);
  lv_obj_set_ext_click_area(b, 4);
  lv_obj_t *l = mkLabel(b, &font_icon_24, iconGlyph(icon));
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)idx);
  return b;
}

// Regler und Diagramme sollen das Wischen zwischen den Seiten nicht auslösen
static void noScrollChain(lv_obj_t *o) {
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN_VER);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
}

static TileType parseType(const char *type) {
  static const struct { const char *n; TileType t; } M[] = {
      {"switch", T_SWITCH}, {"button", T_BUTTON}, {"thermostat", T_THERMO}, {"clock", T_CLOCK},
      {"text", T_TEXT}, {"slider", T_SLIDER}, {"shutter", T_SHUTTER}, {"color", T_COLOR}, {"wheel", T_WHEEL},
      {"chart", T_CHART}, {"scene", T_SCENE}, {"goto", T_GOTO}, {"alarm", T_ALARM},
      {"image", T_IMAGE}, {"timer", T_TIMER}};
  for (auto &m : M)
    if (!strcmp(type, m.n)) return m.t;
  return T_VALUE;
}

// ---------------- Hervorhebung beim Drücken ----------------
// Erst nach 60 ms: Beim Wischen ist der Finger dann schon unterwegs, und die Kachel muss nicht zweimal gezeichnet werden
static lv_obj_t *prObj = nullptr;
static uint32_t prSince = 0;

static void pressed(lv_event_t *e) {
  pressTick(true);
  prObj = (lv_obj_t *)lv_event_get_current_target(e);
  prSince = millis();
}

void pressTick(bool end) {
  if (!prObj) return;
  if (end || !lv_obj_has_state(prObj, LV_STATE_PRESSED)) {
    lv_obj_remove_state(prObj, LV_STATE_USER_1);
    prObj = nullptr;
  } else if (millis() - prSince >= 60) {
    lv_obj_add_state(prObj, LV_STATE_USER_1);
  }
}

void pressForget() { prObj = nullptr; }

// ---------------- Aufbau ----------------
void buildTile(lv_obj_t *page, JsonObject c, int cellW, int cellH, int gap, int top) {
  Tile t;
  t.cfg = c;
  t.type = parseType(c["type"] | "value");
  t.state = c["state"] | "";
  t.target = c["target"] | "";
  t.fb = c["fb"] | "";
  t.ct = c["ct"] | "";
  t.mode = c["mode"] | "";
  t.power = c["power"] | "";
  t.lock = c["lock"] | "";
  tileColors(t);
  int col = c["col"] | 0, row = c["row"] | 0;
  t.w = c["w"] | 1;
  t.h = c["h"] | 1;
  int x = gap + col * (cellW + gap), y = top + row * (cellH + gap);
  int w = t.w * cellW + (t.w - 1) * gap, h = t.h * cellH + (t.h - 1) * gap;
  t.pxW = w;
  t.pxH = h;
  t.narrow = w < NARROW_W;
  size_t idx = tiles.size();

  lv_obj_t *o = lv_obj_create(page);
  lv_obj_remove_style_all(o);
  lv_obj_add_style(o, &stTile, 0);
  lv_obj_add_style(o, &stTileOn, LV_STATE_CHECKED);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  t.obj = o;
  bool big = t.w >= 2 || t.h >= 2;
  const char *icon = c["icon"];
  const char *label = c["label"] | "";
  if (t.type == T_GOTO) {   // ohne eigene Angaben: Icon und Titel der Zielseite
    JsonObject dst = Layout::doc()["pages"][(c["page"] | 0) - 1];
    if (!icon || !*icon) icon = dst["icon"];
    if (!*label) label = dst["title"] | "";
  }
  if (c["color"].is<const char *>()) lv_obj_set_style_bg_color(o, lv_color_hex(parseColor(c["color"], th.tile)), 0);
  if (t.txt != th.text) lv_obj_set_style_text_color(o, lv_color_hex(t.txt), 0);

  bool wheelPopup = t.type == T_WHEEL && ((c["popup"] | false) || t.w < 2 || t.h < 2);
  bool primary = wheelPopup || t.type == T_SWITCH || t.type == T_BUTTON || t.type == T_SCENE || t.type == T_COLOR ||
                 t.type == T_GOTO || (t.type == T_SHUTTER && t.target.length()) || t.type == T_THERMO || t.type == T_CHART || t.type == T_ALARM;
  primary = primary || t.type == T_TIMER;
  bool longAct = (c["longAction"].is<const char *>() && strlen(c["longAction"])) || (schedCapable(t.type) && schedEditable(t));
  if (primary || longAct) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, tileEvent, LV_EVENT_SHORT_CLICKED, (void *)idx);
    lv_obj_add_event_cb(o, tileEvent, LV_EVENT_LONG_PRESSED, (void *)idx);
  }
  if (t.type == T_SWITCH || t.type == T_BUTTON || t.type == T_SCENE || t.type == T_COLOR || t.type == T_THERMO ||
      t.type == T_CHART || t.type == T_GOTO || t.type == T_ALARM || t.type == T_TIMER || wheelPopup)
  {
    lv_obj_add_style(o, &stTilePr, LV_STATE_USER_1);
    lv_obj_add_event_cb(o, pressed, LV_EVENT_PRESSED, nullptr);
  }

  // Standard-Aufbau: Icon oben links, Beschriftung unten links
  bool std = t.type == T_VALUE || t.type == T_SWITCH || t.type == T_BUTTON || t.type == T_SCENE || t.type == T_COLOR ||
             t.type == T_GOTO;
  if (std) {
    t.icon = mkIcon(o, icon, !(t.type == T_VALUE && !big));
    lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
    // zweites Icon für den Zustand „aus“ (nur wo es einen Zustand gibt)
    const char *iconOff = c["iconOff"] | "";
    bool hasState = t.type == T_SWITCH || ((t.type == T_BUTTON || t.type == T_SCENE) && t.fb.length());
    if (*iconOff && hasState) {
      t.iconOff = mkIcon(o, iconOff, true);
      lv_obj_align(t.iconOff, LV_ALIGN_TOP_LEFT, 0, 0);
      lv_obj_add_flag(t.icon, LV_OBJ_FLAG_HIDDEN);   // bis ein Wert da ist: „aus“
      if (!icon || !*icon) {                          // ohne Icon für „an“: dort nichts zeigen
        lv_obj_delete(t.icon);
        t.icon = nullptr;
      }
    }
    t.label = mkLabel(o, labelFont(c, &font_text_16), label);
    lv_obj_set_width(t.label, w - 20);
    lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_opa(t.label, 190, 0);
    // schmale Wert-Kachel: Beschriftung einzeilig, sonst läuft sie in den Wert
    if (t.narrow && t.type == T_VALUE && t.h < 2) lv_obj_set_height(t.label, lv_font_get_line_height(labelFont(c, &font_text_16)));
    lv_obj_align(t.label, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  }
  // schmale Regler und Thermostate: Beschriftung als eigene Zeile unter Icon und Wert (wenn die Höhe reicht)
  auto narrowLabel = [&]() {
    const lv_font_t *f = labelFont(c, &font_text_16);
    lv_obj_set_style_text_font(t.label, f, 0);
    lv_obj_set_size(t.label, w - 20, lv_font_get_line_height(f));
    lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_opa(t.label, 190, 0);
    lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, 0, 25);
    setShown(t.label, h >= 90);
  };

  switch (t.type) {
    case T_VALUE:
      t.value = mkLabel(o, &font_text_28, "–");
      if (t.w >= 2) lv_obj_align(t.value, LV_ALIGN_RIGHT_MID, 0, -6);
      else lv_obj_align(t.value, LV_ALIGN_LEFT_MID, 0, 2);
      break;
    case T_GOTO:   // kleiner Pfeil als Zeichen, dass es woanders hingeht
      t.value = mkLabel(o, &font_icon_24, iconGlyph("chevron-right"));
      lv_obj_set_style_text_opa(t.value, 140, 0);
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 4, 0);
      break;
    case T_SWITCH:
      t.value = mkLabel(o, valueFont(c, "", false, &font_text_16), "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 0, 2);
      break;
    case T_COLOR:
      t.ctrl = lv_obj_create(o);
      lv_obj_remove_style_all(t.ctrl);
      lv_obj_set_size(t.ctrl, 30, 30);
      lv_obj_set_style_radius(t.ctrl, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(t.ctrl, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(0x808080), 0);
      lv_obj_set_style_border_width(t.ctrl, 2, 0);
      lv_obj_set_style_border_color(t.ctrl, lv_color_hex(th.text), 0);
      lv_obj_set_style_border_opa(t.ctrl, 120, 0);
      lv_obj_remove_flag(t.ctrl, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_align(t.ctrl, LV_ALIGN_TOP_RIGHT, 0, 4);
      t.value = mkLabel(o, &font_text_16, "–");
      lv_obj_set_style_text_opa(t.value, 160, 0);
      lv_obj_align(t.value, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
      if (t.w < 2) lv_obj_add_flag(t.value, LV_OBJ_FLAG_HIDDEN);
      break;
    case T_ALARM: {
      t.icon = mkLabel(o, t.h >= 2 ? &font_icon_40 : &font_icon_24, iconGlyph("shield-outline"));
      lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
      t.sub = mkLabel(o, &font_text_16, "");
      lv_obj_align(t.sub, LV_ALIGN_TOP_RIGHT, 0, 2);
      const lv_font_t *f = labelFont(c, &font_text_16);
      const int lh = *label ? lv_font_get_line_height(f) : 0;
      t.label = mkLabel(o, f, label);
      lv_obj_set_size(t.label, w - 20, lh);
      lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
      lv_obj_set_style_text_opa(t.label, 190, 0);
      lv_obj_align(t.label, LV_ALIGN_BOTTOM_LEFT, 0, 0);
      t.value = mkLabel(o, &font_text_20, "");
      lv_obj_set_width(t.value, w - 20);
      lv_label_set_long_mode(t.value, LV_LABEL_LONG_MODE_CLIP);
      lv_obj_align(t.value, LV_ALIGN_BOTTOM_LEFT, 0, -lh);
      break;
    }
    case T_THERMO: {
      t.icon = mkIcon(o, icon, false);
      lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
      t.label = mkLabel(o, labelFont(c, &font_text_20), label);
      lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, icon ? 30 : 0, 0);
      t.value = mkLabel(o, t.h >= 2 ? &font_text_28 : &font_text_20, "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 0, t.h >= 2 ? -4 : 0);
      if (t.narrow) {
        narrowLabel();
        t.sub = mkLabel(o, &font_text_28, "–");
        lv_obj_align(t.sub, LV_ALIGN_BOTTOM_MID, 0, 2);
        break;
      }
      int bs = t.h >= 2 ? 64 : 46;
      lv_obj_t *mi = mkSmallBtn(o, "minus", thermoMinus, idx);
      lv_obj_set_size(mi, bs, bs - 8);
      lv_obj_align(mi, LV_ALIGN_BOTTOM_LEFT, 0, 0);
      lv_obj_t *pl = mkSmallBtn(o, "plus", thermoPlus, idx);
      lv_obj_set_size(pl, bs, bs - 8);
      lv_obj_align(pl, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
      t.sub = mkLabel(o, valueFont(c, "", true, (t.h >= 2 && t.w >= 2) ? &font_num_48 : &font_text_28), "–");
      lv_obj_set_style_text_color(t.sub, lv_color_hex(th.accent), 0);
      lv_obj_align(t.sub, LV_ALIGN_BOTTOM_MID, 0, t.h >= 2 ? 0 : 2);
      if (t.h >= 2) {
        lv_obj_t *cap = mkLabel(o, &font_text_16, "Soll");
        lv_obj_set_style_text_opa(cap, 150, 0);
        lv_obj_align_to(cap, t.sub, LV_ALIGN_OUT_TOP_MID, 0, -2);
        // Betriebsart unter der Beschriftung (nur wenn ein Datenpunkt dafür eingetragen ist)
        if (t.mode.length() || t.power.length()) {
          t.extra = mkLabel(o, &font_text_16, "");
          lv_obj_set_style_text_opa(t.extra, 170, 0);
          lv_obj_align(t.extra, LV_ALIGN_TOP_LEFT, 0, 30);
        }
      }
      break;
    }
    case T_WHEEL: {
      // Kleine Kacheln (oder "popup") zeigen den Kreis nur an, Antippen öffnet ein Fenster mit großem Kreis.
      // Große Kacheln: direkt auf dem Kreis wählen, Helligkeit ("target") rechts, Ein/Aus ("power") oben rechts.
      bool popup = (c["popup"] | false) || t.w < 2 || t.h < 2;
      bool bri = t.target.length() > 0 && !popup;
      bool pwr = t.power.length() > 0 && !popup;
      t.label = mkLabel(o, labelFont(c, &font_text_16), label);
      lv_obj_set_style_text_opa(t.label, 190, 0);
      lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, 0, 0);
      int cw = w - 20, ch = h - 20, top = (*label || pwr) ? (pwr ? 36 : 24) : 0;
      int d = min(cw - (bri ? 44 : 0), ch - top);
      if (d < 30) d = 30;
      d &= ~1;
      t.ctrl = lv_image_create(o);
      const lv_image_dsc_t *img = wheelImage(d);
      if (img) lv_image_set_src(t.ctrl, img);
      lv_obj_set_size(t.ctrl, d, d);
      int wx = bri ? (cw - 44 - d) / 2 : (cw - d) / 2;
      int wy = top + (ch - top - d) / 2;
      lv_obj_set_pos(t.ctrl, wx, wy);
      if (!popup) {
        lv_obj_add_flag(t.ctrl, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(t.ctrl, LV_OBJ_FLAG_PRESS_LOCK);
        noScrollChain(t.ctrl);
        lv_obj_set_ext_click_area(t.ctrl, 8);
        for (lv_event_code_t ev : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
          lv_obj_add_event_cb(t.ctrl, wheelEvent, ev, (void *)idx);
      } else {
        lv_obj_remove_flag(t.ctrl, LV_OBJ_FLAG_CLICKABLE);
      }
      t.sub = wheelMarker(o, d >= 120 ? 22 : d >= 60 ? 16 : 12);
      wheelMark(t, 0, 0);
      t.value = mkLabel(o, &font_text_16, "");
      lv_obj_set_style_text_opa(t.value, 170, 0);
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, pwr ? -50 : 0, pwr ? 6 : 0);
      if (popup) lv_obj_add_flag(t.value, LV_OBJ_FLAG_HIDDEN);
      if (pwr) {
        t.icon = mkSmallBtn(o, "power", wheelPowerBtn, idx);   // t.icon = Ein/Aus-Knopf
        lv_obj_set_size(t.icon, 44, 32);
        lv_obj_align(t.icon, LV_ALIGN_TOP_RIGHT, 0, 0);
      }
      if (bri) {
        t.extra = lv_slider_create(o);
        lv_slider_set_range(t.extra, c["min"] | 0, c["max"] | 100);
        lv_obj_set_size(t.extra, 22, d - 10);
        lv_obj_align(t.extra, LV_ALIGN_TOP_RIGHT, -10, wy + 5);
        lv_obj_set_ext_click_area(t.extra, 14);
        lv_obj_set_style_bg_color(t.extra, lv_color_hex(th.btn), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(t.extra, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_color(t.extra, lv_color_hex(0xffffff), LV_PART_INDICATOR);
        lv_obj_set_style_bg_grad_color(t.extra, lv_color_hex(0x404040), LV_PART_INDICATOR);
        lv_obj_set_style_bg_grad_dir(t.extra, LV_GRAD_DIR_VER, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(t.extra, lv_color_hex(0xffffff), LV_PART_KNOB);
        lv_obj_set_style_pad_all(t.extra, 5, LV_PART_KNOB);
        lv_obj_set_style_shadow_width(t.extra, 6, LV_PART_KNOB);
        lv_obj_set_style_shadow_opa(t.extra, 80, LV_PART_KNOB);
        noScrollChain(t.extra);
        for (lv_event_code_t ev : {LV_EVENT_PRESSED, LV_EVENT_VALUE_CHANGED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
          lv_obj_add_event_cb(t.extra, wheelBriEvent, ev, (void *)idx);
      }
      break;
    }
    case T_SLIDER: {
      t.icon = mkIcon(o, icon, false);
      lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
      t.label = mkLabel(o, labelFont(c, &font_text_16), label);
      lv_obj_set_width(t.label, w - 20 - 30 - 60);
      lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
      lv_obj_set_style_text_opa(t.label, 190, 0);
      lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, icon ? 30 : 0, 2);
      if (t.narrow) narrowLabel();
      t.value = mkLabel(o, valueFont(c, "", true, t.h >= 2 ? &font_text_28 : &font_text_20), "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 0, 0);
      double step = c["step"] | 1.0;
      t.div = step < 1 ? round(1.0 / step) : 1;
      t.ctrl = lv_slider_create(o);
      lv_slider_set_range(t.ctrl, (int32_t)lround((c["min"] | 0.0) * t.div), (int32_t)lround((c["max"] | 100.0) * t.div));
      lv_obj_set_size(t.ctrl, w - 20 - 24, t.h >= 2 ? 22 : 14);
      lv_obj_align(t.ctrl, LV_ALIGN_BOTTOM_MID, 0, t.h >= 2 ? -14 : -8);
      lv_obj_set_ext_click_area(t.ctrl, 16);
      lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(th.btn), LV_PART_MAIN);
      lv_obj_set_style_bg_opa(t.ctrl, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(th.accent), LV_PART_INDICATOR);
      lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(0xffffff), LV_PART_KNOB);
      lv_obj_set_style_pad_all(t.ctrl, t.h >= 2 ? 6 : 5, LV_PART_KNOB);
      lv_obj_set_style_shadow_width(t.ctrl, 6, LV_PART_KNOB);
      lv_obj_set_style_shadow_opa(t.ctrl, 80, LV_PART_KNOB);
      noScrollChain(t.ctrl);
      lv_obj_add_event_cb(t.ctrl, sliderEvent, LV_EVENT_PRESSED, (void *)idx);
      lv_obj_add_event_cb(t.ctrl, sliderEvent, LV_EVENT_VALUE_CHANGED, (void *)idx);
      lv_obj_add_event_cb(t.ctrl, sliderEvent, LV_EVENT_RELEASED, (void *)idx);
      lv_obj_add_event_cb(t.ctrl, sliderEvent, LV_EVENT_PRESS_LOST, (void *)idx);
      break;
    }
    case T_SHUTTER: {
      t.icon = mkIcon(o, icon ? icon : "blinds", false);
      lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
      t.label = mkLabel(o, labelFont(c, &font_text_16), label);
      lv_obj_set_width(t.label, w - 20 - 30 - 50);
      lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
      lv_obj_set_style_text_opa(t.label, 190, 0);
      lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, 30, 2);
      t.value = mkLabel(o, valueFont(c, "", true, t.h >= 2 && w >= 150 ? &font_text_28 : &font_text_20), "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, t.narrow ? -12 : -16, 0);
      if (t.narrow) lv_obj_add_flag(t.label, LV_OBJ_FLAG_HIDDEN);   // der Platz gehört den Tasten
      else if (w < 150) {   // neben dem Wert ist kein Platz: darunter, bei nur einer Zeile weglassen
        const lv_font_t *f = labelFont(c, &font_text_16);
        lv_obj_set_size(t.label, w - 36, lv_font_get_line_height(f));
        lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, 0, 36);
        setShown(t.label, t.h >= 2);
      }
      // senkrechter Balken rechts: geschlossener Anteil
      t.ctrl = lv_bar_create(o);
      lv_bar_set_range(t.ctrl, 0, 100);
      lv_bar_set_orientation(t.ctrl, LV_BAR_ORIENTATION_VERTICAL);
      lv_obj_set_size(t.ctrl, 8, h - 20);
      lv_obj_align(t.ctrl, LV_ALIGN_TOP_RIGHT, 6, 0);
      lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(th.btn), LV_PART_MAIN);
      lv_obj_set_style_bg_color(t.ctrl, lv_color_hex(th.accent), LV_PART_INDICATOR);
      lv_bar_set_mode(t.ctrl, LV_BAR_MODE_RANGE);
      lv_bar_set_value(t.ctrl, 100, LV_ANIM_OFF);
      lv_bar_set_start_value(t.ctrl, 100, LV_ANIM_OFF);
      lv_obj_remove_flag(t.ctrl, LV_OBJ_FLAG_CLICKABLE);
      // Tasten auf / stopp / ab
      lv_obj_t *row = lv_obj_create(o);
      lv_obj_remove_style_all(row);
      lv_obj_set_size(row, w - 20 - 14, t.h >= 2 ? 56 : 40);
      lv_obj_align(row, LV_ALIGN_BOTTOM_LEFT, 0, 0);
      lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
      lv_obj_set_style_pad_column(row, 6, 0);
      lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
      lv_event_cb_t cbs[3] = {shUp, shStop, shDown};
      const char *ics[3] = {"chevron-up", "stop", "chevron-down"};
      for (int k = 0; k < 3; k++) {
        lv_obj_t *b = mkSmallBtn(row, ics[k], cbs[k], idx);
        lv_obj_set_height(b, lv_pct(100));
        lv_obj_set_flex_grow(b, 1);
      }
      if (!(c["stop"].is<const char *>() && strlen(c["stop"]))) lv_obj_add_flag(lv_obj_get_child(row, 1), LV_OBJ_FLAG_HIDDEN);
      break;
    }
    case T_CHART: {
      // Linien: die erste aus state/unit/name/lineColor, weitere aus "lines" (bis 5 insgesamt)
      static const uint32_t PALETTE[CHART_LINES] = {0, 0x4fc3f7, 0xffb74d, 0xe57373, 0xba68c8};
      {
        ChartLine l;
        l.state = t.state;
        l.name = c["name"] | "";
        l.unit = c["unit"] | "";
        l.color = parseColor(c["lineColor"] | "", th.accent);
        t.lines.push_back(l);
      }
      for (JsonObject e : c["lines"].as<JsonArray>()) {
        if (t.lines.size() >= CHART_LINES) break;
        const char *st = e["state"] | "";
        if (!*st) continue;
        ChartLine l;
        l.state = st;
        l.name = e["name"] | "";
        l.unit = e["unit"] | (c["unit"] | "");
        l.color = parseColor(e["color"] | "", PALETTE[t.lines.size()]);
        l.right = !strcmp(e["axis"] | "", "r");
        t.lines.push_back(l);
      }
      bool multi = t.lines.size() > 1;
      t.label = mkLabel(o, labelFont(c, &font_text_16), label);
      lv_obj_set_style_text_opa(t.label, 190, 0);
      lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, 0, 2);
      t.value = mkLabel(o, valueFont(c, "", true, &font_text_20), "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 0, 0);
      int legH = 0;
      if (multi) {
        // Legende unter dem Diagramm; Name und Wert stehen dort, oben rechts bleibt frei
        lv_obj_add_flag(t.value, LV_OBJ_FLAG_HIDDEN);
        int perRow = max(1, (w - 20) / 120), rows = (t.lines.size() + perRow - 1) / perRow;
        perRow = (t.lines.size() + rows - 1) / rows;   // gleichmäßig verteilen
        legH = rows * 20 + 4;
        lv_obj_t *leg = lv_obj_create(o);
        lv_obj_remove_style_all(leg);
        lv_obj_set_size(leg, w - 20, rows * 20);
        lv_obj_align(leg, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_obj_remove_flag(leg, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(leg, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_flex_flow(leg, LV_FLEX_FLOW_ROW_WRAP);
        int iw = (w - 20) / perRow;
        for (auto &l : t.lines) chartLegendItem(leg, l.color, &l.leg, iw - 4);
      }
      t.ctrl = lv_chart_create(o);
      lv_obj_set_size(t.ctrl, w - 20, max(20, h - 20 - 30 - legH));
      lv_obj_align(t.ctrl, LV_ALIGN_TOP_MID, 0, 30);
      lv_chart_set_type(t.ctrl, LV_CHART_TYPE_LINE);
      lv_chart_set_point_count(t.ctrl, CHART_PTS);
      lv_chart_set_div_line_count(t.ctrl, 3, 0);
      lv_obj_set_style_bg_opa(t.ctrl, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(t.ctrl, 0, 0);
      lv_obj_set_style_pad_all(t.ctrl, 0, 0);
      lv_obj_set_style_line_color(t.ctrl, lv_color_hex(th.text), LV_PART_MAIN);
      lv_obj_set_style_line_opa(t.ctrl, 30, LV_PART_MAIN);
      lv_obj_set_style_line_width(t.ctrl, 2, LV_PART_ITEMS);
      lv_obj_set_style_width(t.ctrl, 0, LV_PART_INDICATOR);
      lv_obj_set_style_height(t.ctrl, 0, LV_PART_INDICATOR);
      lv_obj_remove_flag(t.ctrl, LV_OBJ_FLAG_CLICKABLE);
      for (auto &l : t.lines) {
        l.ser = lv_chart_add_series(t.ctrl, lv_color_hex(l.color), l.right ? LV_CHART_AXIS_SECONDARY_Y : LV_CHART_AXIS_PRIMARY_Y);
        lv_chart_set_all_values(t.ctrl, l.ser, LV_CHART_POINT_NONE);
      }
      t.ser = t.lines[0].ser;
      break;
    }
    case T_CLOCK: {
      lv_obj_set_style_bg_opa(o, c["bg"] | false ? th.tileOpa : LV_OPA_TRANSP, 0);
      const lv_font_t *f = valueFont(c, "00:00", true, (h >= 90) ? &font_num_48 : &font_text_28);
      t.value = mkLabel(o, f, "--:--");
      t.sub = mkLabel(o, labelFont(c, &font_text_20), "");
      lv_obj_set_style_text_opa(t.sub, 190, 0);
      if (t.w >= 3 && f != &font_num_96) {
        lv_obj_align(t.value, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_align(t.sub, LV_ALIGN_RIGHT_MID, -4, 0);
      } else {
        lv_obj_align(t.value, LV_ALIGN_CENTER, 0, -12);
        lv_obj_align(t.sub, LV_ALIGN_BOTTOM_MID, 0, 0);
      }
      break;
    }
    case T_IMAGE: imageBuild(t, label, labelFont(c, &font_text_16)); break;
    case T_TIMER: timerBuild(t, label); break;
    case T_TEXT: {
      lv_obj_set_style_bg_opa(o, c["bg"] | false ? th.tileOpa : LV_OPA_TRANSP, 0);
      t.value = mkLabel(o, labelFont(c, big ? &font_text_20 : &font_text_16), c["text"] | "");
      lv_obj_set_width(t.value, w - 20);
      lv_label_set_long_mode(t.value, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_style_text_align(t.value, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_style_text_opa(t.value, 170, 0);
      lv_obj_center(t.value);
      break;
    }
    default:
      break;
  }
  if (t.type != T_WHEEL && t.type != T_ALARM) setIconColor(t.icon, t.iconCol);   // dort ist es der Ein/Aus-Knopf
  tiles.push_back(t);
  schedBadge(tiles.back());
  refreshTile(tiles.back());
  refreshLock(tiles.back());
  if (t.type == T_CHART) refreshChart(tiles.back());
}

}  // namespace Gui
