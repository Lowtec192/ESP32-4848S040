#include "Gui.h"
#include "config.h"
#include "Board.h"
#include "Settings.h"
#include "Layout.h"
#include "Values.h"
#include "Icons.h"
#include <lvgl.h>
#include <vector>
#include <time.h>

LV_FONT_DECLARE(font_text_16);
LV_FONT_DECLARE(font_text_20);
LV_FONT_DECLARE(font_text_28);
LV_FONT_DECLARE(font_num_48);
LV_FONT_DECLARE(font_icon_24);
LV_FONT_DECLARE(font_icon_40);

namespace Gui {

// ---------------- Farben ----------------
static const uint32_t C_BG = 0x15171c;
static const uint32_t C_HEADER = 0x1d2027;
static const uint32_t C_TILE = 0x262a33;
static const uint32_t C_TILE_PR = 0x343a46;
static const uint32_t C_TEXT = 0xe8eaed;
static const uint32_t C_ON_TEXT = 0x14200a;
static const uint32_t C_RED = 0xd9534f;
static uint32_t accent = 0x7ac143;

enum TileType : uint8_t { T_VALUE, T_SWITCH, T_BUTTON, T_THERMO, T_CLOCK, T_TEXT };

struct Tile {
  TileType type;
  JsonObject cfg;
  lv_obj_t *obj = nullptr, *icon = nullptr, *label = nullptr, *value = nullptr, *sub = nullptr;
  String state, target, fb;
  int w = 1, h = 1;
};

static lv_display_t *disp;
static lv_indev_t *indev;
static lv_obj_t *scrMain = nullptr, *scrSetup = nullptr;
static lv_obj_t *tv = nullptr, *hdrTitle, *hdrTime, *hdrWifi, *hdrLink, *hdrDots;
static lv_obj_t *toastLbl = nullptr, *progBox = nullptr, *progBar, *progLbl;
static lv_timer_t *toastTimer = nullptr;
static std::vector<lv_obj_t *> pages;
static std::vector<Tile> tiles;
static int curPage = 0;
static SetHandler setHandler;
static PageHandler pageHandler;
static lv_style_t stTile, stTilePr, stTileOn, stBtn, stBtnPr;

static uint32_t lastActivity = 0;
static uint8_t sleepLvl = 0;
static int appliedBl = -1;
static bool swallowTouch = false;
static bool wifiOk = false, linkOk = false;
static int wifiRssi = -100;

// ---------------- Hilfen ----------------
static const char *iconGlyph(const char *name) {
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

static uint32_t parseColor(const char *s, uint32_t def) {
  if (!s || s[0] != '#' || strlen(s) != 7) return def;
  return strtoul(s + 1, nullptr, 16);
}

static lv_obj_t *mkLabel(lv_obj_t *parent, const lv_font_t *font, const char *txt = "") {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, txt);
  return l;
}

// Wert aufbereiten: Zuordnung (map), Dezimalstellen, Komma, Einheit
String formatTileValue(const char *raw, int decimals, const char *unit, const char *map) {
  String v = raw ? raw : "";
  if (map && *map) {
    String m = map;
    int pos = 0;
    while (pos < (int)m.length()) {
      int semi = m.indexOf(';', pos);
      if (semi < 0) semi = m.length();
      String pair = m.substring(pos, semi);
      int eq = pair.indexOf('=');
      if (eq > 0) {
        String k = pair.substring(0, eq), t = pair.substring(eq + 1);
        k.trim();
        bool hit = k.equalsIgnoreCase(v);
        if (!hit && (k.equalsIgnoreCase("true") || k.equalsIgnoreCase("false")) && v.length())
          hit = Values::isTrue(v) == k.equalsIgnoreCase("true");
        if (hit) return t;
      }
      pos = semi + 1;
    }
  }
  double d;
  if (decimals >= 0 && Values::toNumber(v, d)) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%.*f", decimals, d);
    v = buf;
  }
  if (settings.decimalComma && Values::toNumber(v, d)) v.replace('.', ',');
  if (unit && *unit && v.length()) {
    if (!strcmp(unit, "%") || !strcmp(unit, "°")) v += unit;
    else { v += ' '; v += unit; }
  }
  return v;
}

static String numToSend(double d) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%.2f", d);
  String s = buf;
  while (s.endsWith("0")) s.remove(s.length() - 1);
  if (s.endsWith(".")) s.remove(s.length() - 1);
  return s;
}

static void emitSet(const String &id, const String &val) {
  if (!id.length()) return;
  Values::set(id, val);   // sofort anzeigen, Adapter bestätigt später
  if (setHandler) setHandler(id, val);
}

// ---------------- Kacheln aktualisieren ----------------
static void refreshTile(Tile &t) {
  JsonObject c = t.cfg;
  switch (t.type) {
    case T_VALUE: {
      String raw = Values::get(t.state, "");
      String txt = raw.length() ? formatTileValue(raw.c_str(), c["decimals"] | -1, c["unit"], c["map"]) : String("–");
      double d;
      bool numeric = Values::toNumber(raw, d) && !(c["map"].is<const char *>());
      lv_obj_set_style_text_font(t.value, (numeric && t.h >= 2) ? &font_num_48 : &font_text_28, 0);
      lv_label_set_text(t.value, txt.c_str());
      break;
    }
    case T_SWITCH: {
      String raw = Values::get(t.state, "");
      const char *onV = c["onValue"];
      bool on = onV ? raw == onV : Values::isTrue(raw);
      if (on) lv_obj_add_state(t.obj, LV_STATE_CHECKED); else lv_obj_remove_state(t.obj, LV_STATE_CHECKED);
      String txt;
      if (!raw.length()) txt = "–";
      else if (c["map"].is<const char *>()) txt = formatTileValue(raw.c_str(), -1, nullptr, c["map"]);
      else txt = on ? "An" : "Aus";
      lv_label_set_text(t.value, txt.c_str());
      break;
    }
    case T_BUTTON: {
      if (t.fb.length()) {
        String raw = Values::get(t.fb, "");
        const char *fv = c["fbValue"];
        bool on = (fv && *fv) ? raw == fv : Values::isTrue(raw);
        if (on) lv_obj_add_state(t.obj, LV_STATE_CHECKED); else lv_obj_remove_state(t.obj, LV_STATE_CHECKED);
      }
      break;
    }
    case T_THERMO: {
      int dec = c["decimals"] | 1;
      const char *unit = c["unit"] | "°C";
      String ist = Values::get(t.state, "");
      String soll = Values::get(t.target, "");
      lv_label_set_text(t.value, ist.length() ? formatTileValue(ist.c_str(), dec, unit, nullptr).c_str() : "–");
      lv_label_set_text(t.sub, soll.length() ? formatTileValue(soll.c_str(), dec, unit, nullptr).c_str() : "–");
      break;
    }
    default:
      break;
  }
}

void onValue(const String &id, const String &val) {
  for (auto &t : tiles)
    if (t.state == id || t.target == id || t.fb == id) refreshTile(t);
}

// ---------------- Ereignisse ----------------
static void tileClicked(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  if (t.type == T_SWITCH) {
    String raw = Values::get(t.state, "");
    const char *onV = c["onValue"];
    bool on = onV ? raw == onV : Values::isTrue(raw);
    emitSet(t.state, on ? String(c["offValue"] | "false") : String(c["onValue"] | "true"));
  } else if (t.type == T_BUTTON) {
    emitSet(t.state, String(c["value"] | "true"));
  }
}

static void thermoStep(size_t i, int dir) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  double step = c["step"] | 0.5, mn = c["min"] | 5.0, mx = c["max"] | 30.0, cur;
  if (!Values::toNumber(Values::get(t.target, ""), cur)) cur = c["default"] | 20.0;
  cur = round((cur + dir * step) / step) * step;
  if (cur < mn) cur = mn;
  if (cur > mx) cur = mx;
  emitSet(t.target, numToSend(cur));
}
static void thermoMinus(lv_event_t *e) { thermoStep((size_t)lv_event_get_user_data(e), -1); }
static void thermoPlus(lv_event_t *e) { thermoStep((size_t)lv_event_get_user_data(e), +1); }

static void updateHeader();

static void pageChanged(lv_event_t *) {
  lv_obj_t *act = lv_tileview_get_tile_active(tv);
  for (size_t i = 0; i < pages.size(); i++)
    if (pages[i] == act && (int)i != curPage) {
      curPage = i;
      updateHeader();
      if (pageHandler) pageHandler(curPage);
    }
}

// ---------------- Aufbau ----------------
static void initStyles() {
  lv_style_init(&stTile);
  lv_style_set_bg_color(&stTile, lv_color_hex(C_TILE));
  lv_style_set_bg_opa(&stTile, LV_OPA_COVER);
  lv_style_set_radius(&stTile, 14);
  lv_style_set_pad_all(&stTile, 10);
  lv_style_set_text_color(&stTile, lv_color_hex(C_TEXT));
  lv_style_init(&stTilePr);
  lv_style_set_bg_color(&stTilePr, lv_color_hex(C_TILE_PR));
  lv_style_set_transform_scale(&stTilePr, 245);
  lv_style_init(&stTileOn);
  lv_style_set_bg_color(&stTileOn, lv_color_hex(accent));
  lv_style_set_text_color(&stTileOn, lv_color_hex(C_ON_TEXT));
  lv_style_init(&stBtn);
  lv_style_set_bg_color(&stBtn, lv_color_hex(0x3a404d));
  lv_style_set_bg_opa(&stBtn, LV_OPA_COVER);
  lv_style_set_radius(&stBtn, 10);
  lv_style_set_text_color(&stBtn, lv_color_hex(C_TEXT));
  lv_style_init(&stBtnPr);
  lv_style_set_bg_color(&stBtnPr, lv_color_hex(accent));
  lv_style_set_text_color(&stBtnPr, lv_color_hex(C_ON_TEXT));
}

static lv_obj_t *mkSmallBtn(lv_obj_t *parent, const char *icon, lv_event_cb_t cb, size_t idx) {
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_add_style(b, &stBtn, 0);
  lv_obj_add_style(b, &stBtnPr, LV_STATE_PRESSED);
  lv_obj_set_ext_click_area(b, 6);
  lv_obj_t *l = mkLabel(b, &font_icon_24, iconGlyph(icon));
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)idx);
  return b;
}

static void buildTile(lv_obj_t *page, JsonObject c, int cellW, int cellH, int gap, int top) {
  Tile t;
  t.cfg = c;
  const char *type = c["type"] | "value";
  t.type = !strcmp(type, "switch") ? T_SWITCH : !strcmp(type, "button") ? T_BUTTON :
           !strcmp(type, "thermostat") ? T_THERMO : !strcmp(type, "clock") ? T_CLOCK :
           !strcmp(type, "text") ? T_TEXT : T_VALUE;
  t.state = c["state"] | "";
  t.target = c["target"] | "";
  t.fb = c["fb"] | "";
  int col = c["col"] | 0, row = c["row"] | 0;
  t.w = c["w"] | 1;
  t.h = c["h"] | 1;
  int x = gap + col * (cellW + gap), y = top + row * (cellH + gap);
  int w = t.w * cellW + (t.w - 1) * gap, h = t.h * cellH + (t.h - 1) * gap;
  size_t idx = tiles.size();

  lv_obj_t *o = lv_obj_create(page);
  lv_obj_remove_style_all(o);
  lv_obj_add_style(o, &stTile, 0);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  t.obj = o;
  bool big = t.w >= 2 || t.h >= 2;
  const char *icon = c["icon"];
  const char *label = c["label"] | "";
  if (c["color"].is<const char *>()) lv_obj_set_style_bg_color(o, lv_color_hex(parseColor(c["color"], C_TILE)), 0);

  if (t.type == T_SWITCH || t.type == T_BUTTON) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(o, &stTilePr, LV_STATE_PRESSED);
    lv_obj_add_style(o, &stTileOn, LV_STATE_CHECKED);
    lv_obj_add_event_cb(o, tileClicked, LV_EVENT_CLICKED, (void *)idx);
  }

  if (t.type != T_CLOCK && t.type != T_TEXT && t.type != T_THERMO) {
    t.icon = mkLabel(o, (t.type == T_VALUE && !big) ? &font_icon_24 : &font_icon_40, iconGlyph(icon));
    lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
    t.label = mkLabel(o, &font_text_16, label);
    lv_obj_set_width(t.label, w - 20);
    lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_opa(t.label, 190, 0);
    lv_obj_align(t.label, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  }

  switch (t.type) {
    case T_VALUE:
      t.value = mkLabel(o, &font_text_28, "–");
      if (t.w >= 2) lv_obj_align(t.value, LV_ALIGN_RIGHT_MID, 0, -6);
      else lv_obj_align(t.value, LV_ALIGN_LEFT_MID, 0, 2);
      break;
    case T_SWITCH:
      t.value = mkLabel(o, &font_text_16, "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 0, 2);
      break;
    case T_THERMO: {
      t.icon = mkLabel(o, &font_icon_24, iconGlyph(icon));
      lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
      t.label = mkLabel(o, &font_text_20, label);
      lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, icon ? 30 : 0, 0);
      t.value = mkLabel(o, t.h >= 2 ? &font_text_28 : &font_text_20, "–");
      lv_obj_align(t.value, LV_ALIGN_TOP_RIGHT, 0, t.h >= 2 ? -4 : 0);
      int bs = t.h >= 2 ? 64 : 46;
      lv_obj_t *mi = mkSmallBtn(o, "minus", thermoMinus, idx);
      lv_obj_set_size(mi, bs, bs - 8);
      lv_obj_align(mi, LV_ALIGN_BOTTOM_LEFT, 0, 0);
      lv_obj_t *pl = mkSmallBtn(o, "plus", thermoPlus, idx);
      lv_obj_set_size(pl, bs, bs - 8);
      lv_obj_align(pl, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
      t.sub = mkLabel(o, (t.h >= 2 && t.w >= 2) ? &font_num_48 : &font_text_28, "–");
      lv_obj_set_style_text_color(t.sub, lv_color_hex(accent), 0);
      lv_obj_align(t.sub, LV_ALIGN_BOTTOM_MID, 0, t.h >= 2 ? 0 : 2);
      if (t.h >= 2) {
        lv_obj_t *cap = mkLabel(o, &font_text_16, "Soll");
        lv_obj_set_style_text_opa(cap, 150, 0);
        lv_obj_align_to(cap, t.sub, LV_ALIGN_OUT_TOP_MID, 0, -2);
      }
      break;
    }
    case T_CLOCK:
      lv_obj_set_style_bg_opa(o, c["bg"] | false ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      t.value = mkLabel(o, (h >= 90) ? &font_num_48 : &font_text_28, "--:--");
      t.sub = mkLabel(o, &font_text_20, "");
      lv_obj_set_style_text_opa(t.sub, 190, 0);
      if (t.w >= 3) {
        lv_obj_align(t.value, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_align(t.sub, LV_ALIGN_RIGHT_MID, -4, 0);
      } else {
        lv_obj_align(t.value, LV_ALIGN_CENTER, 0, -12);
        lv_obj_align(t.sub, LV_ALIGN_BOTTOM_MID, 0, 0);
      }
      break;
    case T_TEXT: {
      lv_obj_set_style_bg_opa(o, c["bg"] | false ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      t.value = mkLabel(o, big ? &font_text_20 : &font_text_16, c["text"] | "");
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
  tiles.push_back(t);
  refreshTile(tiles.back());
}

static void updateHeader() {
  if (!scrMain) return;
  JsonArray ps = Layout::doc()["pages"];
  const char *title = (curPage < (int)ps.size()) ? (ps[curPage]["title"] | "") : "";
  lv_label_set_text(hdrTitle, title);
  uint32_t n = lv_obj_get_child_count(hdrDots);
  for (uint32_t i = 0; i < n; i++) {
    lv_obj_t *d = lv_obj_get_child(hdrDots, i);
    lv_obj_set_style_bg_opa(d, (int)i == curPage ? LV_OPA_COVER : LV_OPA_30, 0);
  }
}

static void updateClock() {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  bool valid = tm.tm_year > 120;
  char hm[8] = "--:--", date[40] = "";
  static const char *WD[] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
  static const char *MO[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August",
                             "September", "Oktober", "November", "Dezember"};
  if (valid) {
    snprintf(hm, sizeof(hm), "%02d:%02d", tm.tm_hour, tm.tm_min);
    snprintf(date, sizeof(date), "%s, %d. %s", WD[tm.tm_wday], tm.tm_mday, MO[tm.tm_mon]);
  }
  if (scrMain) lv_label_set_text(hdrTime, hm);
  for (auto &t : tiles)
    if (t.type == T_CLOCK) {
      lv_label_set_text(t.value, hm);
      lv_label_set_text(t.sub, date);
    }
}

static void updateStatusIcons() {
  if (!scrMain) return;
  const char *w = !wifiOk ? "wifi-off" : wifiRssi > -55 ? "wifi-strength-4" : wifiRssi > -67 ? "wifi-strength-3" :
                  wifiRssi > -78 ? "wifi-strength-2" : "wifi-strength-1";
  lv_label_set_text(hdrWifi, iconGlyph(w));
  lv_obj_set_style_text_color(hdrWifi, lv_color_hex(wifiOk ? C_TEXT : C_RED), 0);
  lv_label_set_text(hdrLink, iconGlyph(linkOk ? "link-variant" : "link-variant-off"));
  lv_obj_set_style_text_color(hdrLink, lv_color_hex(linkOk ? accent : C_RED), 0);
}

void rebuild() {
  accent = parseColor(Layout::doc()["theme"]["accent"], 0x7ac143);
  lv_style_set_bg_color(&stTileOn, lv_color_hex(accent));
  lv_style_set_bg_color(&stBtnPr, lv_color_hex(accent));

  lv_obj_t *old = scrMain;
  tiles.clear();
  pages.clear();
  scrMain = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scrMain, lv_color_hex(C_BG), 0);
  lv_obj_set_style_text_color(scrMain, lv_color_hex(C_TEXT), 0);
  lv_obj_remove_flag(scrMain, LV_OBJ_FLAG_SCROLLABLE);

  // Kopfzeile
  lv_obj_t *hdr = lv_obj_create(scrMain);
  lv_obj_remove_style_all(hdr);
  lv_obj_set_size(hdr, SCREEN_W, 48);
  lv_obj_set_style_bg_color(hdr, lv_color_hex(C_HEADER), 0);
  lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, 0);
  lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(hdr, 3, 0);
  lv_obj_set_style_border_color(hdr, lv_color_hex(accent), 0);
  hdrTitle = mkLabel(hdr, &font_text_20, "");
  lv_obj_align(hdrTitle, LV_ALIGN_LEFT_MID, 14, -1);
  hdrTime = mkLabel(hdr, &font_text_20, "--:--");
  lv_obj_align(hdrTime, LV_ALIGN_RIGHT_MID, -14, -1);
  hdrWifi = mkLabel(hdr, &font_icon_24, "");
  lv_obj_align(hdrWifi, LV_ALIGN_RIGHT_MID, -72, -1);
  hdrLink = mkLabel(hdr, &font_icon_24, "");
  lv_obj_align(hdrLink, LV_ALIGN_RIGHT_MID, -102, -1);
  hdrDots = lv_obj_create(hdr);
  lv_obj_remove_style_all(hdrDots);
  lv_obj_set_size(hdrDots, LV_SIZE_CONTENT, 10);
  lv_obj_set_flex_flow(hdrDots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(hdrDots, 8, 0);
  lv_obj_align(hdrDots, LV_ALIGN_CENTER, 20, 0);

  // Seiten
  JsonDocument &d = Layout::doc();
  int cols = d["grid"]["cols"] | 4, rows = d["grid"]["rows"] | 4;
  const int gap = 8, top = 6, areaH = SCREEN_H - 48 - top - gap;
  int cellW = (SCREEN_W - (cols + 1) * gap) / cols;
  int cellH = (areaH - (rows - 1) * gap) / rows;

  tv = lv_tileview_create(scrMain);
  lv_obj_set_size(tv, SCREEN_W, SCREEN_H - 48);
  lv_obj_set_pos(tv, 0, 48);
  lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
  lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(tv, pageChanged, LV_EVENT_VALUE_CHANGED, nullptr);

  JsonArray ps = d["pages"];
  int n = ps.size();
  for (int i = 0; i < n; i++) {
    lv_dir_t dir = (lv_dir_t)((i > 0 ? LV_DIR_LEFT : 0) | (i < n - 1 ? LV_DIR_RIGHT : 0));
    lv_obj_t *pg = lv_tileview_add_tile(tv, i, 0, dir);
    lv_obj_remove_flag(pg, LV_OBJ_FLAG_SCROLLABLE);
    pages.push_back(pg);
    for (JsonObject t : ps[i]["tiles"].as<JsonArray>()) buildTile(pg, t, cellW, cellH, gap, top);
    lv_obj_t *dot = lv_obj_create(hdrDots);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 8, 8);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(C_TEXT), 0);
  }
  if (n <= 1) lv_obj_add_flag(hdrDots, LV_OBJ_FLAG_HIDDEN);
  if (curPage >= n) curPage = 0;
  lv_tileview_set_tile_by_index(tv, curPage, 0, LV_ANIM_OFF);

  updateHeader();
  updateClock();
  updateStatusIcons();
  if (!scrSetup || lv_screen_active() != scrSetup) lv_screen_load(scrMain);
  if (old) lv_obj_delete(old);
}

void showSetup(const String &apSsid, const String &ip) {
  if (scrSetup) lv_obj_delete(scrSetup);
  scrSetup = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scrSetup, lv_color_hex(C_BG), 0);
  lv_obj_set_style_text_color(scrSetup, lv_color_hex(C_TEXT), 0);
  lv_obj_t *t = mkLabel(scrSetup, &font_text_28, "WLAN einrichten");
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 24);
  lv_obj_t *qr = lv_qrcode_create(scrSetup);
  lv_qrcode_set_size(qr, 190);
  lv_qrcode_set_dark_color(qr, lv_color_hex(0x000000));
  lv_qrcode_set_light_color(qr, lv_color_hex(0xffffff));
  String data = "WIFI:T:nopass;S:" + apSsid + ";;";
  lv_qrcode_update(qr, data.c_str(), data.length());
  lv_obj_set_style_border_color(qr, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_border_width(qr, 8, 0);
  lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 76);
  String info = "1. QR-Code scannen oder mit\n\"" + apSsid + "\" verbinden\n2. Im Browser http://" + ip + " öffnen";
  lv_obj_t *l = mkLabel(scrSetup, &font_text_20, info.c_str());
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -30);
  lv_screen_load(scrSetup);
}

void showMain() {
  if (scrMain) lv_screen_load(scrMain);
  if (scrSetup) { lv_obj_delete(scrSetup); scrSetup = nullptr; }
}

void showPage(int p, bool anim) {
  if (!tv || p < 0 || p >= (int)pages.size()) return;
  lv_tileview_set_tile_by_index(tv, p, 0, anim ? LV_ANIM_ON : LV_ANIM_OFF);
  if (curPage != p) {
    curPage = p;
    updateHeader();
    if (pageHandler) pageHandler(curPage);
  }
}

int page() { return curPage; }
int pageCount() { return pages.size(); }
void onSet(SetHandler h) { setHandler = h; }
void onPage(PageHandler h) { pageHandler = h; }

void setStatus(bool wifi, int rssi, bool link) {
  if (wifi == wifiOk && link == linkOk && abs(rssi - wifiRssi) < 4) return;
  wifiOk = wifi; wifiRssi = rssi; linkOk = link;
  updateStatusIcons();
}

void applyRotation() {
  Board::setRotation(settings.rotation);
  lv_obj_invalidate(lv_screen_active());
}

void toast(const String &text, uint32_t ms) {
  if (!toastLbl) {
    toastLbl = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(toastLbl, &font_text_20, 0);
    lv_obj_set_style_bg_color(toastLbl, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(toastLbl, 200, 0);
    lv_obj_set_style_text_color(toastLbl, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_pad_hor(toastLbl, 16, 0);
    lv_obj_set_style_pad_ver(toastLbl, 8, 0);
    lv_obj_set_style_radius(toastLbl, 18, 0);
  }
  lv_label_set_text(toastLbl, text.c_str());
  lv_obj_align(toastLbl, LV_ALIGN_BOTTOM_MID, 0, -20);
  lv_obj_remove_flag(toastLbl, LV_OBJ_FLAG_HIDDEN);
  if (toastTimer) lv_timer_delete(toastTimer);
  toastTimer = lv_timer_create([](lv_timer_t *) {
    lv_obj_add_flag(toastLbl, LV_OBJ_FLAG_HIDDEN);
    toastTimer = nullptr;
  }, ms, nullptr);
  lv_timer_set_repeat_count(toastTimer, 1);
}

void progress(const String &title, int pct) {
  if (pct < 0) {
    if (progBox) { lv_obj_delete(progBox); progBox = nullptr; }
    return;
  }
  if (!progBox) {
    progBox = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(progBox);
    lv_obj_set_size(progBox, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(progBox, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(progBox, LV_OPA_COVER, 0);
    progLbl = mkLabel(progBox, &font_text_28, "");
    lv_obj_set_style_text_color(progLbl, lv_color_hex(C_TEXT), 0);
    lv_obj_align(progLbl, LV_ALIGN_CENTER, 0, -40);
    progBar = lv_bar_create(progBox);
    lv_obj_set_size(progBar, 360, 18);
    lv_obj_align(progBar, LV_ALIGN_CENTER, 0, 20);
    lv_obj_set_style_bg_color(progBar, lv_color_hex(C_TILE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(progBar, lv_color_hex(accent), LV_PART_INDICATOR);
  }
  lv_label_set_text(progLbl, title.c_str());
  lv_bar_set_value(progBar, pct, LV_ANIM_OFF);
  wake();
  Board::panelResync();   // während Updates wird laufend in den Flash geschrieben
  lv_timer_handler();
}

// ---------------- Bildschirmschoner ----------------
void wake() {
  lastActivity = millis();
  sleepLvl = 0;
}

uint8_t sleepLevel() { return sleepLvl; }

static void updateSleep() {
  uint32_t idle = (millis() - lastActivity) / 1000;
  uint8_t lvl = 0;
  if (settings.offAfter && idle >= settings.offAfter) lvl = 2;
  else if (settings.dimAfter && idle >= settings.dimAfter) lvl = 1;
  if (progBox) lvl = 0;
  if (scrSetup && lv_screen_active() == scrSetup) lvl = 0;   // Einrichtung nie abdunkeln
  if (lvl != sleepLvl) Serial.printf("[gui] Anzeige %s\n", lvl == 2 ? "aus" : lvl == 1 ? "gedimmt" : "an");
  sleepLvl = lvl;
  int bl = lvl == 2 ? 0 : lvl == 1 ? min(settings.dimBrightness, settings.brightness) : settings.brightness;
  if (bl != appliedBl) {
    Board::setBacklight(bl);
    appliedBl = bl;
  }
  if (settings.homeAfter && idle >= settings.homeAfter && curPage != 0 && lv_screen_active() == scrMain)
    showPage(0, false);
}

// ---------------- LVGL-Anbindung ----------------
static void flushCb(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  Board::gfx->draw16bitRGBBitmap(a->x1, a->y1, (uint16_t *)px, lv_area_get_width(a), lv_area_get_height(a));
  lv_display_flush_ready(d);
}

static void touchCb(lv_indev_t *, lv_indev_data_t *data) {
  int16_t x, y;
  bool down = Board::touchRead(x, y);
  if (down) {
    if (sleepLvl > 0) swallowTouch = true;   // erste Berührung weckt nur auf
    wake();
  }
  if (swallowTouch) {
    if (!down) swallowTouch = false;
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  data->point.x = x;
  data->point.y = y;
  data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void begin() {
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  disp = lv_display_create(SCREEN_W, SCREEN_H);
  // Zeichenpuffer: 2 x 24 Zeilen intern (zusammen 45 kB), Rest des internen RAM bleibt für WLAN
  const uint32_t lines = 24;
  size_t bytes = SCREEN_W * lines * 2;
  void *b1 = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  void *b2 = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!b1) b1 = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  if (!b2) b2 = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  lv_display_set_buffers(disp, b1, b2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flushCb);

  indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);

  lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(C_BG), 0);
  initStyles();
  wake();
  Values::onChange([](const String &id, const String &v) { onValue(id, v); });
}

void loop() {
  static uint32_t lastSec = 0;
  lv_timer_handler();
  if (millis() - lastSec >= 1000) {
    lastSec = millis();
    updateClock();
    updateSleep();
  }
}

}  // namespace Gui
