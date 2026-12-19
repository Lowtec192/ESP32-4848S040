#include "Gui.h"
#include "GuiInternal.h"
#include "config.h"
#include "Board.h"
#include "Settings.h"
#include "Picsum.h"
#include "Layout.h"
#include "Values.h"
#include "Slides.h"
#include "Matrix.h"
#include "Boot.h"
#include "Sd.h"
#include "Snap.h"
#include "Store.h"
#include <time.h>

namespace Gui {

Theme th;

static lv_display_t *disp;
static lv_indev_t *indev;
static lv_obj_t *scrMain = nullptr, *scrSetup = nullptr, *scrSaver = nullptr;
static lv_obj_t *tv = nullptr, *hdrTitle, *hdrTime, *hdrWifi, *hdrLink, *hdrDots;
static lv_obj_t *svTime = nullptr, *svDate = nullptr, *svVal = nullptr, *svImg = nullptr;
static lv_obj_t *toastLbl = nullptr, *progBox = nullptr, *progBar, *progLbl;
static lv_timer_t *toastTimer = nullptr;
static std::vector<lv_obj_t *> pages;
static int curPage = 0;
static SetHandler setHandler;
static PageHandler pageHandler;

static uint32_t lastActivity = 0;
static uint8_t sleepLvl = 0;
static int appliedBl = -1;
static bool swallowTouch = false;
static bool wifiOk = false, linkOk = false;
static int wifiRssi = -100;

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

// Farben aus layout.theme übernehmen
static void loadTheme() {
  JsonObject t = Layout::doc()["theme"];
  th.light = !strcmp(t["mode"] | "dark", "light");
  th.accent = parseColor(t["accent"], 0x7ac143);
  th.red = 0xd9534f;
  if (th.light) {
    th.bg = 0xe9ecef; th.header = 0xffffff; th.tile = 0xffffff; th.tilePr = 0xdfe3e8;
    th.text = 0x22262b; th.btn = 0xe3e7ec; th.onText = 0x14200a;
  } else {
    th.bg = 0x15171c; th.header = 0x1d2027; th.tile = 0x262a33; th.tilePr = 0x343a46;
    th.text = 0xe8eaed; th.btn = 0x3a404d; th.onText = 0x14200a;
  }
  th.bgImage = ((t["bgImage"] | false) || Picsum::image()) && Assets::background();   // picsum an = Hintergrund an
  // eigene Hintergründe einzelner Seiten zählen ebenfalls (Kacheln dann halbtransparent)
  for (JsonObject p : Layout::doc()["pages"].as<JsonArray>()) {
    const char *b = p["bg"] | "";
    if (*b && strcmp(b, "-") && Assets::hasPageBackground(b)) th.bgImage = true;
  }
  int opa = t["tileOpa"] | 100;
  th.tileOpa = th.bgImage ? (uint8_t)(constrain(opa, 10, 100) * 255 / 100) : LV_OPA_COVER;
}

static void updateHeader();
static lv_obj_t *bgObj = nullptr;

// Hintergrund der aktuellen Seite: eigener ("bg": Name), keiner ("-") oder der allgemeine
static void updateBackground() {
  if (!bgObj) return;
  JsonArray ps = Layout::doc()["pages"];
  const char *b = curPage < (int)ps.size() ? (ps[curPage]["bg"] | "") : "";
  const lv_image_dsc_t *img = nullptr;
  if (!strcmp(b, "-")) img = nullptr;
  else if (*b) img = Assets::pageBackground(b);
  if (!img && strcmp(b, "-") && ((Layout::doc()["theme"]["bgImage"] | false) || Picsum::image())) img = Assets::background();
  if (img) {
    lv_image_set_src(bgObj, img);
    lv_obj_remove_flag(bgObj, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(bgObj, LV_OBJ_FLAG_HIDDEN);
  }
}

// dasselbe als Pixelzeilen, für die Seitenbilder (Snap.cpp)
void pageBgRows(int page, int y, int h, uint16_t *out) {
  JsonArray ps = Layout::doc()["pages"];
  const char *b = page < (int)ps.size() ? (ps[page]["bg"] | "") : "";
  if (th.bgImage && strcmp(b, "-")) {
    if (*b && Assets::pageBackgroundRows(b, y, h, out)) return;
    if ((Layout::doc()["theme"]["bgImage"] | false) || Picsum::image())
      if (const lv_image_dsc_t *img = Assets::background()) {
        memcpy(out, img->data + (size_t)y * SCREEN_W * 2, (size_t)h * SCREEN_W * 2);
        return;
      }
  }
  std::fill(out, out + (size_t)h * SCREEN_W, lv_color_to_u16(lv_color_hex(th.bg)));
}

static void pageChanged(lv_event_t *) {
  lv_obj_t *act = lv_tileview_get_tile_active(tv);
  for (size_t i = 0; i < pages.size(); i++)
    if (pages[i] == act && (int)i != curPage) {
      curPage = i;
      updateHeader();
      updateBackground();
      if (pageHandler) pageHandler(curPage);
    }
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

static void updateSaverValue();

static void updateClock() {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  bool valid = tm.tm_year > 120;
  char hm[8] = "--:--", date[40] = "", sdate[16] = "";   // sdate: kurz für schmale Uhr-Kacheln
  static const char *WD[] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
  static const char *MO[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August",
                             "September", "Oktober", "November", "Dezember"};
  if (valid) {
    snprintf(hm, sizeof(hm), "%02d:%02d", tm.tm_hour, tm.tm_min);
    snprintf(date, sizeof(date), "%s, %d. %s", WD[tm.tm_wday], tm.tm_mday, MO[tm.tm_mon]);
    snprintf(sdate, sizeof(sdate), "%.2s %d.%d.", WD[tm.tm_wday], tm.tm_mday, tm.tm_mon + 1);
  }
  if (scrMain) lv_label_set_text(hdrTime, hm);
  static char lastHm[8] = "";
  const bool minute = strcmp(hm, lastHm) != 0;
  strcpy(lastHm, hm);
  for (auto &t : tiles)
    if (t.type == T_CLOCK) {
      clockTile(t, hm, date, sdate);
      if (minute) Snap::dirty(pageOf(t.obj));
    }
  if (scrSaver && svTime) {
    lv_label_set_text(svTime, hm);
    lv_label_set_text(svDate, date);
    updateSaverValue();
  }
}

static void updateStatusIcons() {
  if (!scrMain) return;
  const char *w = !wifiOk ? "wifi-off" : wifiRssi > -55 ? "wifi-strength-4" : wifiRssi > -67 ? "wifi-strength-3" :
                  wifiRssi > -78 ? "wifi-strength-2" : "wifi-strength-1";
  lv_label_set_text(hdrWifi, iconGlyph(w));
  lv_obj_set_style_text_color(hdrWifi, lv_color_hex(wifiOk ? th.text : th.red), 0);
  lv_label_set_text(hdrLink, iconGlyph(linkOk ? "link-variant" : "link-variant-off"));
  lv_obj_set_style_text_color(hdrLink, lv_color_hex(linkOk ? th.accent : th.red), 0);
}

// ---------------- Bildschirmschoner-Uhr ----------------
static void updateSaverValue() {
  JsonObject sv = Layout::doc()["saver"];
  const char *id = sv["state"] | "";
  if (!scrSaver || !svVal || !*id) return;
  String raw = Values::get(id, "");
  String txt = raw.length() ? formatTileValue(raw.c_str(), sv["decimals"] | 1, sv["unit"], nullptr) : String("–");
  const char *lbl = sv["label"] | "";
  if (*lbl) txt = String(lbl) + "  " + txt;
  lv_label_set_text(svVal, txt.c_str());
}

static const char *saverMode() { return Layout::doc()["saver"]["mode"] | "dim"; }

static void showSaver() {
  if (scrSaver) return;
  Snap::release();                 // Diashow und Matrix-Regen brauchen den Speicher
  JsonObject sv = Layout::doc()["saver"];
  bool slides = !strcmp(saverMode(), "slides") && Slides::start(sv["interval"] | 20, sv["shuffle"] | false, sv["source"] | "auto");
  bool overlay = strcmp(sv["overlay"] | "clock", "none") != 0;
  scrSaver = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scrSaver, lv_color_hex(0x000000), 0);
  lv_obj_set_style_text_color(scrSaver, lv_color_hex(0xe8eaed), 0);
  lv_obj_remove_flag(scrSaver, LV_OBJ_FLAG_SCROLLABLE);
  svTime = svDate = svVal = svImg = nullptr;
  if (slides) {
    // Diashow: Bild über den ganzen Schirm, Uhr in einem dunklen Streifen unten
    svImg = lv_image_create(scrSaver);
    lv_obj_set_pos(svImg, 0, 0);
    lv_obj_add_flag(svImg, LV_OBJ_FLAG_HIDDEN);
    if (overlay) {
      lv_obj_t *bar = lv_obj_create(scrSaver);
      lv_obj_remove_style_all(bar);
      lv_obj_set_size(bar, SCREEN_W, 104);
      lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
      lv_obj_set_style_bg_color(bar, lv_color_hex(0x000000), 0);
      lv_obj_set_style_bg_opa(bar, 150, 0);
      svTime = mkLabel(bar, &font_num_48, "--:--");
      lv_obj_align(svTime, LV_ALIGN_LEFT_MID, 22, 0);
      svDate = mkLabel(bar, &font_text_20, "");
      lv_obj_set_style_text_opa(svDate, 200, 0);
      lv_obj_align(svDate, LV_ALIGN_TOP_RIGHT, -22, 20);
      svVal = mkLabel(bar, &font_text_28, "");
      lv_obj_set_style_text_color(svVal, lv_color_hex(th.accent), 0);
      lv_obj_align(svVal, LV_ALIGN_BOTTOM_RIGHT, -22, -16);
    }
  } else {
    svTime = mkLabel(scrSaver, &font_num_96, "--:--");
    lv_obj_align(svTime, LV_ALIGN_CENTER, 0, -50);
    svDate = mkLabel(scrSaver, &font_text_28, "");
    lv_obj_set_style_text_opa(svDate, 170, 0);
    lv_obj_align(svDate, LV_ALIGN_CENTER, 0, 30);
    svVal = mkLabel(scrSaver, &font_text_28, "");
    lv_obj_set_style_text_color(svVal, lv_color_hex(th.accent), 0);
    lv_obj_align(svVal, LV_ALIGN_CENTER, 0, 90);
  }
  closePopup();
  lv_screen_load(scrSaver);
  updateClock();
  // Matrix-Regen als Schoner (die Uhr darunter bleibt als Rückfall, falls der Regen endet)
  if (!strcmp(saverMode(), "matrix")) Matrix::saverStart(sv["mxAll"] | false);
  if (!strcmp(saverMode(), "mxclock")) Matrix::saverStart(sv["mxAll"] | false, true);
}

static void hideSaver() {
  if (!scrSaver) return;
  Matrix::saverEnd();
  if (Slides::active()) Slides::stop();
  if (scrMain) lv_screen_load(scrMain);
  lv_obj_delete(scrSaver);
  scrSaver = nullptr;
  svTime = svDate = svVal = svImg = nullptr;
}

static bool saverClock() { return strcmp(saverMode(), "dim") != 0; }
// ---------------- Wischen zwischen den Seiten ----------------
// Ob geblättert wird, entscheidet nicht LVGL, sondern pageSwipeEnd(): LVGL berechnet den Schwung nur aus den letzten
// 99 ms. Dauert ein Bild 60 ms oder länger, gilt ein schneller Wischer damit als Stillstand, und die Seite springt zurück.
static const int SWIPE_N = 12;
static struct {
  int16_t x[SWIPE_N];
  uint32_t t[SWIPE_N];
  uint8_t n = 0;                   // Messpunkte seit dem Aufsetzen, die letzten SWIPE_N liegen in x und t
  bool down = false;               // Finger liegt auf
  int16_t x0 = 0;                  // hier hat er aufgesetzt
  int base = 0, target = 0;        // Seite beim Aufsetzen, Ziel der laufenden Animation
  int8_t dir = 0;                  // Ergebnis beim Loslassen: Seite zurück, bleiben, weiter
  bool scroll = false, ended = false;   // LVGL verschiebt gerade eine Seite; Loslassen ist verarbeitet
  uint32_t frames = 0, since = 0;  // Messung: Bilder seit Beginn des Wischens
  bool measure = false;
} sw;
// Wischen mit fertigen Seitenbildern (Snap.h): LVGL ruht, die Bilder werden direkt verschoben
static struct {
  bool on = false, want = false;   // läuft; LVGL hat das Wischen gerade erkannt
  bool settle = false;             // Finger weg, Seite gleitet ans Ziel
  int go = -1;                     // Seite ohne Finger wechseln (showPage)
  int page = 0, target = 0;        // gezeigte Seite, Ziel
  int off = 0, from = 0;           // Verschiebung in Pixeln, > 0: die nächste Seite kommt herein
  uint32_t t0 = 0, dur = 0, shown = 0;   // shown: Zähler der angezeigten Bilder zu Beginn des Gleitens
  int8_t dir = 1;                  // letzte Richtung: diese Nachbarseite wird zuerst vorbereitet
  uint32_t redrawAt = 0;           // danach zeichnet LVGL die Seite noch einmal selbst
  bool last = false;               // letztes Wischen lief so
} fast;
static void swipeBegin(lv_event_t *e);
static void fastEnd(bool drawn);

// ---------------- Aufbau ----------------
void rebuild() {
  fast.on = fast.want = false;
  fast.go = -1;
  Snap::reset();
  pressForget();
  closePopup();
  hideSaver();
  loadTheme();
  applyThemeToStyles();

  lv_obj_t *old = scrMain;
  tiles.clear();
  pages.clear();
  scrMain = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scrMain, lv_color_hex(th.bg), 0);
  lv_obj_set_style_text_color(scrMain, lv_color_hex(th.text), 0);
  lv_obj_remove_flag(scrMain, LV_OBJ_FLAG_SCROLLABLE);
  bgObj = nullptr;
  if (th.bgImage) {
    bgObj = lv_image_create(scrMain);
    lv_obj_set_pos(bgObj, 0, 0);
  }

  // Kopfzeile
  lv_obj_t *hdr = lv_obj_create(scrMain);
  lv_obj_remove_style_all(hdr);
  lv_obj_set_size(hdr, SCREEN_W, 48);
  lv_obj_set_style_bg_color(hdr, lv_color_hex(th.header), 0);
  lv_obj_set_style_bg_opa(hdr, th.bgImage ? 200 : LV_OPA_COVER, 0);
  lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(hdr, 3, 0);
  lv_obj_set_style_border_color(hdr, lv_color_hex(th.accent), 0);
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
  // Das Standard-Design färbt den (unsichtbaren) Rollbalken beim Wischen um – und zeichnet dafür die ganze Seite neu
  lv_obj_remove_style(tv, nullptr, LV_PART_SCROLLBAR | LV_STATE_ANY);
  lv_obj_add_event_cb(tv, pageChanged, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(tv, swipeBegin, LV_EVENT_SCROLL_BEGIN, nullptr);

  JsonArray ps = d["pages"];
  int n = ps.size();
  for (int i = 0; i < n; i++) {
    lv_dir_t dir = (lv_dir_t)((i > 0 ? LV_DIR_LEFT : 0) | (i < n - 1 ? LV_DIR_RIGHT : 0));
    lv_obj_t *pg = lv_tileview_add_tile(tv, i, 0, dir);
    lv_obj_remove_flag(pg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(pg, LV_OPA_TRANSP, 0);
    pages.push_back(pg);
    for (JsonObject t : ps[i]["tiles"].as<JsonArray>()) buildTile(pg, t, cellW, cellH, gap, top);
    lv_obj_t *dot = lv_obj_create(hdrDots);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 8, 8);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(th.text), 0);
  }
  if (n <= 1) lv_obj_add_flag(hdrDots, LV_OBJ_FLAG_HIDDEN);
  menuBuild(scrMain, hdr);
  if (curPage >= n) curPage = 0;
  lv_tileview_set_tile_by_index(tv, curPage, 0, LV_ANIM_OFF);

  updateHeader();
  updateBackground();
  updateClock();
  updateStatusIcons();
  if (!scrSetup || lv_screen_active() != scrSetup) lv_screen_load(scrMain);
  if (old) lv_obj_delete(old);
  Boot::remember();
}

void showSetup(const String &apSsid, const String &ip) {
  if (scrSetup) lv_obj_delete(scrSetup);
  scrSetup = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scrSetup, lv_color_hex(0x15171c), 0);
  lv_obj_set_style_text_color(scrSetup, lv_color_hex(0xe8eaed), 0);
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
  if (anim && abs(p - curPage) == 1 && !fast.on && lv_screen_active() == scrMain) {   // gleitend: macht loop()
    fast.go = p;
    return;
  }
  if (fast.on) fastEnd(false);
  fast.go = -1;
  sw.target = p;
  lv_tileview_set_tile_by_index(tv, p, 0, anim ? LV_ANIM_ON : LV_ANIM_OFF);
  if (curPage != p) {
    curPage = p;
    updateHeader();
    updateBackground();
    if (pageHandler) pageHandler(curPage);
  }
}

lv_obj_t *pageObj(int p) { return p >= 0 && p < (int)pages.size() ? pages[p] : nullptr; }

int pageOf(lv_obj_t *tile) {
  lv_obj_t *p = tile ? lv_obj_get_parent(tile) : nullptr;
  for (size_t i = 0; i < pages.size(); i++)
    if (pages[i] == p) return i;
  return -1;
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
  if (Matrix::running()) return;   // würde vom Regen übermalt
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
  hideSaver();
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
    Boot::abort();
    closePopup();
    hideSaver();
    progBox = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(progBox);
    lv_obj_set_size(progBox, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(progBox, lv_color_hex(0x15171c), 0);
    lv_obj_set_style_bg_opa(progBox, LV_OPA_COVER, 0);
    progLbl = mkLabel(progBox, &font_text_28, "");
    lv_obj_set_style_text_color(progLbl, lv_color_hex(0xe8eaed), 0);
    lv_obj_align(progLbl, LV_ALIGN_CENTER, 0, -40);
    progBar = lv_bar_create(progBox);
    lv_obj_set_size(progBar, 360, 18);
    lv_obj_align(progBar, LV_ALIGN_CENTER, 0, 20);
    lv_obj_set_style_bg_color(progBar, lv_color_hex(0x262a33), LV_PART_MAIN);
    lv_obj_set_style_bg_color(progBar, lv_color_hex(th.accent), LV_PART_INDICATOR);
  }
  lv_label_set_text(progLbl, title.c_str());
  lv_bar_set_value(progBar, pct, LV_ANIM_OFF);
  wake();
  Board::panelResync();   // während Updates wird laufend in den Flash geschrieben
  lv_timer_handler();
}

// ---------------- Bildschirmschoner ----------------
static void updateSleep();

void wake() {
  lastActivity = millis();
  forcedOff = false;
  if (sleepLvl) {
    sleepLvl = 0;
    hideSaver();
  }
}

uint8_t sleepLevel() { return sleepLvl; }

void screenOff() {
  closePopup();
  menuClose(false);
  forcedOff = true;
  updateSleep();
}

static void updateSleep() {
  uint32_t idle = (millis() - lastActivity) / 1000;
  uint8_t lvl = 0;
  if (settings.offAfter && idle >= settings.offAfter) lvl = 2;
  else if (settings.dimAfter && idle >= settings.dimAfter) lvl = 1;
  if (forcedOff) lvl = 2;
  if (cleaningUntil) lvl = 0;
  if (progBox) lvl = 0;
  if (Boot::active() || (alarmRinging() && !forcedOff)) { lvl = 0; lastActivity = millis(); }   // Alarm: hell lassen
  if (scrSetup && lv_screen_active() == scrSetup) lvl = 0;   // Einrichtung nie abdunkeln
  if (Matrix::running() && !Matrix::saverRunning()) {          // Regen für alle: hell lassen
    lvl = 0;
    lastActivity = millis();
    forcedOff = false;
  }
  if (lvl != sleepLvl) Serial.printf("[gui] Anzeige %s\n", lvl == 2 ? "aus" : lvl == 1 ? "Bildschirmschoner" : "an");
  sleepLvl = lvl;
  if (lvl >= 1) menuClose(false);
  bool slidesMode = !strcmp(saverMode(), "slides") || !strcmp(saverMode(), "matrix") ||
                    !strcmp(saverMode(), "mxclock");   // aufwendige Schoner
  if (lvl == 2 && slidesMode && scrSaver) hideSaver();   // dunkel: Diashow nicht weiter dekodieren
  if (lvl >= 1 && !(lvl == 2 && slidesMode) && saverClock() && lv_screen_active() == scrMain && !forcedOff) showSaver();
  if (lvl == 0) hideSaver();
  int dimBl = min(settings.dimBrightness, settings.brightness);
  int svBri = Layout::doc()["saver"]["bright"] | 0;   // Diashow: eigene Helligkeit, 0 = wie gedimmt
  if ((svImg || Matrix::saverRunning()) && svBri > 0) dimBl = svBri;
  int bl = lvl == 2 ? 0 : lvl == 1 ? dimBl : settings.brightness;
  if (bl != appliedBl) {
    Board::setBacklight(bl);
    appliedBl = bl;
  }
  if (settings.homeAfter && idle >= settings.homeAfter && curPage != 0 && lv_screen_active() != scrSetup) {
    closePopup();
    menuClose(false);
    showPage(0, false);
  }
}

// ---------------- LVGL-Anbindung ----------------
static void touchPoll(bool force);
static void flushCb(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  if (!Boot::capture(a->x1, a->y1, a->x2, a->y2, (const uint16_t *)px)) {
    Matrix::onFlush(a->x1, a->y1, a->x2, a->y2);
    Board::gfx->draw16bitRGBBitmap(a->x1, a->y1, (uint16_t *)px, lv_area_get_width(a), lv_area_get_height(a));
  }
  touchPoll(false);
  lv_display_flush_ready(d);
}

static std::function<void()> palmHandler;
void onPalm(std::function<void()> h) { palmHandler = h; }

// Patsch-Geste: flache Hand
static bool palmHold = false;   // nach dem Auslösen Berührungen ignorieren, bis die Hand weg ist
static void palmFire() {
  palmHold = true;
  Events::add("Patsch-Geste erkannt");
  if (palmHandler) palmHandler();
  const String &a = settings.palmAction;
  if (a == "off") screenOff();
  else if (a == "clean") startCleaning();
  else if (a == "home") showPage(0);
  else if (a == "page") showPage(settings.palmPage - 1);
  else if (a == "actions") runActions(settings.palmActions.c_str());
}

// Mehrfinger-Auswertung: flache Hand und Pinch (zwei Finger auseinander/zusammen).
// Beides bricht die laufende Berührung ab, damit darunter nichts ausgelöst wird.
static void gestures(bool down) {
  static uint32_t palmSince = 0;
  static bool palmDone = false, pinching = false;
  static float d0 = 0;
  const Board::TouchInfo &t = Board::touchInfo();
  if (!down) {
    palmSince = 0;
    palmDone = pinching = false;
    return;
  }
  bool palm = t.large || t.n >= settings.palmPoints || (settings.palmSize && t.maxSize >= settings.palmSize);
  if (palm) {
    if (!palmSince) palmSince = millis();
    if (!palmDone) lv_indev_wait_release(indev);
    if (!palmDone && millis() - palmSince >= 300) {
      palmDone = true;
      palmFire();
    }
    return;
  }
  palmSince = 0;
  if (t.n == 2 && !palmDone) {
    float d = hypotf(t.x[1] - t.x[0], t.y[1] - t.y[0]);
    if (!pinching) {
      pinching = true;
      d0 = max(d, 20.0f);
      lv_indev_wait_release(indev);
    } else if (d > d0 * 1.35f || d < d0 * 0.74f) {
      pinchAt((t.x[0] + t.x[1]) / 2, (t.y[0] + t.y[1]) / 2, d > d0 ? 1 : -1);
      d0 = d;
    }
  }
}

// Bedienung aus der Weboberfläche (Übersicht → Panel): kleine Warteschlange, je Lesezyklus ein Ereignis,
// damit auch ein kurzes Antippen (runter + hoch zwischen zwei Lesungen) als Klick ankommt.
struct RemoteEv { int16_t x, y; bool down; };
static RemoteEv remQ[8];
static uint8_t remHead = 0, remCount = 0;
static RemoteEv remCur = {0, 0, false};
static bool remActive = false;
static uint32_t remLast = 0;

void remoteTouch(int x, int y, bool down) {
  RemoteEv e = {(int16_t)constrain(x, 0, SCREEN_W - 1), (int16_t)constrain(y, 0, SCREEN_H - 1), down};
  remLast = millis();
  if (remCount) {   // aufeinanderfolgende Bewegungen zusammenfassen
    RemoteEv &last = remQ[(remHead + remCount - 1) % 8];
    if (last.down && down) { last = e; return; }
  }
  if (remCount == 8) { remHead = (remHead + 1) % 8; remCount--; }   // voll: ältestes verwerfen
  remQ[(remHead + remCount) % 8] = e;
  remCount++;
}

// ---------------- Wischen zwischen den Seiten (Daten: sw, oben) ----------------
static uint16_t swipeMs = 0;       // Zeit je Bild beim letzten Wischen, 0 = noch keins

uint16_t swipeFrameMs() { return swipeMs; }
bool swiping() { return sw.down || sw.measure || fast.on; }
bool swipeFast() { return fast.last; }

// Loslassen: blättern oder hierbleiben?
static int swipeDir() {
  const int e = sw.n - 1;
  if (e < 1) return 0;
  int k = e - 1;   // Geschwindigkeit über die letzten 150 ms
  while (k > 0 && sw.t[e] - sw.t[k - 1] <= 150) k--;
  const float dt = sw.t[e] - sw.t[k], v = dt > 0 ? (sw.x[k] - sw.x[e]) / dt : 0;   // Pixel je ms
  const float way = (float)(sw.x0 - sw.x[e]) / SCREEN_W;   // Anteil der Seite
  const float fast = SCREEN_W / 3000.0f;                   // langsamer als eine Seite in 3 s ist kein Schwung
  if (fabsf(v) >= fast) return (v > 0) != (way > 0) ? 0 : v > 0 ? 1 : -1;   // zurückgeschoben: hierbleiben
  return fabsf(way) >= 0.3f ? (way > 0 ? 1 : -1) : 0;
}

static void swipeTrack(bool down, int16_t x) {
  if (!down) {
    if (sw.down) {
      sw.down = false;
      if (millis() - sw.t[sw.n - 1] > 100) sw.dir = fabsf((float)(sw.x0 - sw.x[sw.n - 1])) >= SCREEN_W * 0.3f ? (sw.x0 > sw.x[sw.n - 1] ? 1 : -1) : 0;
      else sw.dir = swipeDir();
    }
    return;
  }
  if (!sw.down) {
    sw.down = true;
    sw.n = 0;
    sw.x0 = x;
    // schon beim nächsten Wischer, während die Seite noch gleitet: vom Ziel aus weiterzählen
    sw.base = !tv ? 0 : fast.on ? fast.target : lv_obj_is_scrolling(tv) ? sw.target : (lv_obj_get_scroll_x(tv) + SCREEN_W / 2) / SCREEN_W;
  }
  if (sw.n == SWIPE_N) {
    memmove(sw.x, sw.x + 1, sizeof(sw.x) - sizeof(sw.x[0]));
    memmove(sw.t, sw.t + 1, sizeof(sw.t) - sizeof(sw.t[0]));
    sw.n--;
  }
  sw.x[sw.n] = x;
  sw.t[sw.n++] = millis();
}

// Finger verschiebt eine Seite (LV_EVENT_SCROLL_BEGIN ohne Animation)
static void swipeBegin(lv_event_t *e) {
  if (lv_event_get_param(e) || !lv_indev_active() || lv_indev_get_scroll_obj(indev) != tv) return;
  if (!fast.on && Snap::count() >= 2 && lv_screen_active() == scrMain) {
    // loop() übernimmt mit Seitenbildern, LVGL fängt gar nicht erst an zu schieben. Klappt das doch nicht, wechselt
    // pageSwipeEnd() die Seite beim Loslassen
    fast.want = true;
    lv_indev_reset(indev, nullptr);
    lv_indev_wait_release(indev);
  }
  sw.scroll = true;
  sw.measure = true;
  sw.frames = 0;
  sw.since = millis();
}

// Nach lv_timer_handler(): LVGL hat das Loslassen schon verarbeitet und seine eigene Animation gestartet, diese hier ersetzt sie
static void pageSwipeEnd() {
  if (sw.ended) {
    sw.ended = false;
    sw.target = constrain(sw.base + sw.dir, 0, (int)pages.size() - 1);
    lv_tileview_set_tile_by_index(tv, sw.target, 0, LV_ANIM_ON);
  }
  if (sw.measure && !sw.scroll && !lv_obj_is_scrolling(tv)) {   // Messung endet mit der Animation
    sw.measure = false;
    if (sw.frames >= 3) { swipeMs = (millis() - sw.since) / sw.frames; fast.last = false; }
  }
}

// ---------------- Touch ----------------
// Der Finger wird auch zwischen zwei Streifen eines Bildes abgefragt (flushCb). Sonst gäbe es nur einen Messpunkt je
// Bild, und ein kurzer Wischer ginge verloren oder zählte als Antippen. Weitergegeben werden Anfang und Ende der Bewegung.
struct TouchEv { int16_t x, y; bool down; };
static TouchEv tq[6];
static uint8_t tqN = 0;
static bool tqDown = false;        // zuletzt an LVGL gemeldet
static uint32_t lastPoll = 0;

static void touchPoll(bool force) {
  if (!force && millis() - lastPoll < 10) return;
  lastPoll = millis();
  TouchEv e = {0, 0, false};
  e.down = Board::touchRead(e.x, e.y);
  if (e.down || sw.down) swipeTrack(e.down, e.x);
  const bool prev = tqN ? tq[tqN - 1].down : tqDown;             // Zustand vor diesem Ereignis
  const bool prev2 = tqN > 1 ? tq[tqN - 2].down : tqN ? tqDown : false;
  if (tqN && e.down == prev && (!e.down || prev2)) { tq[tqN - 1] = e; return; }   // Zwischenpunkte zusammenfassen
  if (tqN == 6) { memmove(tq, tq + 1, sizeof(tq) - sizeof(tq[0])); tqN--; }
  tq[tqN++] = e;
}

// ---------------- Wischen mit Seitenbildern ----------------
static bool fastStart(int target) {
  if (lv_screen_active() != scrMain || popupOpen() || menuIsOpen() || !pageObj(target)) return false;
  lv_refr_now(disp);               // die angetippte Kachel ist wieder normal, offene Änderungen sind gezeichnet
  if (!Snap::ready(target) && !Snap::renderNow(target, curPage)) return false;
  if (!Snap::capture(curPage, target)) return false;
  fast.on = true;
  fast.settle = false;
  fast.page = fast.target = curPage;
  fast.off = 0;
  fast.dir = target > curPage ? 1 : -1;
  sw.measure = true;
  sw.frames = 0;
  sw.since = millis();
  return true;
}

static void fastDraw(int off) {
  if (off == fast.off) return;
  fast.off = off;
  if (off >= 0) Snap::compose(fast.page, fast.page + 1, off);
  else Snap::compose(fast.page - 1, fast.page, SCREEN_W + off);
  if (fast.settle) sw.frames++;
}

static void fastSettle(int target) {
  fast.settle = true;
  fast.target = Snap::ready(target) ? target : fast.page;
  fast.from = fast.off;
  fast.t0 = millis();
  fast.shown = Board::slideFrames();
  sw.frames = 0;
  const int way = abs((fast.target - fast.page) * SCREEN_W - fast.off);
  fast.dur = constrain(way * 280 / SCREEN_W, 80, 220);
}

// Zielseite übernehmen. Auf dem Bildschirm steht sie schon, deshalb muss LVGL sie nicht sofort neu zeichnen
static void fastEnd(bool drawn) {
  const bool moved = fast.target != fast.page;
  if (const uint32_t n = Board::slideFrames() - fast.shown) sw.frames = n;   // zählt, was wirklich zu sehen war
  if (drawn && sw.frames >= 3) { swipeMs = (millis() - fast.t0) / sw.frames; fast.last = true; }
  Snap::finish(moved ? fast.target : -1);
  fast.on = fast.settle = false;
  lv_display_enable_invalidation(disp, false);
  sw.target = fast.target;
  lv_tileview_set_tile_by_index(tv, fast.target, 0, LV_ANIM_OFF);
  lv_display_enable_invalidation(disp, true);
  if (curPage != fast.target) {    // sonst schon über pageChanged()
    curPage = fast.target;
    updateHeader();
    updateBackground();
    if (pageHandler) pageHandler(curPage);
  }
  lv_area_t hdr = {0, 0, SCREEN_W - 1, Snap::HDR - 1};
  if (moved) lv_obj_invalidate_area(scrMain, &hdr);
  if (!drawn || Snap::stale(curPage) || toastLbl) lv_obj_invalidate(scrMain);
  else fast.redrawAt = stampNow() + 1500;
  sw.scroll = sw.ended = sw.measure = false;
}

// true: LVGL bleibt in dieser Runde außen vor
static bool fastLoop() {
  if (fast.want) {
    fast.want = false;
    const int way = sw.n ? sw.x0 - sw.x[sw.n - 1] : 0;
    if (way) fastStart(curPage + (way > 0 ? 1 : -1));
  } else if (fast.go >= 0 && !fast.on && !sw.down) {
    const int p = fast.go;
    fast.go = -1;
    if (p != curPage && fastStart(p)) {
      fastSettle(p);
    } else if (p != curPage) {     // ohne Seitenbilder wie bisher
      sw.target = p;
      lv_tileview_set_tile_by_index(tv, p, 0, LV_ANIM_ON);
    }
  }
  if (!fast.on) return false;
  const bool was = sw.down;
  touchPoll(true);
  tqN = 0;                         // LVGL bekommt davon nichts mit
  if (!fast.settle) {
    if (sw.down) {
      lastActivity = millis();
      int off = sw.x0 - sw.x[sw.n - 1];
      const int other = fast.page + (off > 0 ? 1 : -1);
      if (!Snap::ready(other) || !pageObj(other)) off = constrain(off / 4, -SCREEN_W / 8, SCREEN_W / 8);   // dort ist nichts
      // der Touch zittert um einen Bildpunkt: erst ab zweien folgen, sonst wackelt die Seite unter dem ruhigen Finger
      if (abs(off - fast.off) > 1) fastDraw(constrain(off, -SCREEN_W, SCREEN_W));
      return true;
    }
    fastSettle(constrain(fast.page + sw.dir, 0, (int)pages.size() - 1));
  }
  const bool again = sw.down && !was;   // schon der nächste Wischer
  float f = again ? 1 : min(1.0f, (millis() - fast.t0) / (float)fast.dur);
  f = 1 - (1 - f) * (1 - f) * (1 - f);
  fastDraw(fast.from + (int)lroundf(((fast.target - fast.page) * SCREEN_W - fast.from) * f));
  if (f < 1) return true;
  fastEnd(true);
  if (again) {                     // LVGL: erst loslassen, dann neu aufsetzen
    tq[0] = {sw.x0, tq[0].y, false};
    tq[1] = {sw.x0, tq[0].y, true};
    tqN = 2;
  }
  return false;
}

static void touchCb(lv_indev_t *, lv_indev_data_t *data) {
  touchPoll(true);
  TouchEv e = tq[0];
  tqN--;
  memmove(tq, tq + 1, tqN * sizeof(tq[0]));
  tqDown = e.down;
  data->continue_reading = tqN > 0;
  int16_t x = e.x, y = e.y;
  bool down = e.down;
  bool remote = false;
  if (!down && (remCount || remActive)) {   // echte Berührung hat Vorrang
    if (remCount) {
      remCur = remQ[remHead];
      remHead = (remHead + 1) % 8;
      remCount--;
    }
    if (!remCount && remCur.down && millis() - remLast > 5000) remCur.down = false;   // Browser weg: Finger lösen
    remActive = remCur.down || remCount;
    x = remCur.x;
    y = remCur.y;
    down = remCur.down;
    remote = true;
  }
  if (remote) swipeTrack(down, x);
  if (!down && sw.scroll) { sw.scroll = false; sw.ended = true; }
  if (palmHold) {   // die Hand liegt noch: weder aufwecken noch bedienen
    if (!down) {
      palmHold = false;
      gestures(false);
    }
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  if (down && Boot::active()) {   // Berührung kürzt die Startanimation ab
    Boot::skip();
    swallowTouch = true;
  }
  if (down && !swallowTouch && sleepLvl == 0 && Matrix::running() && !Matrix::saverRunning()) {
    Matrix::stopLocal();   // Berührung beendet den Regen hier (die anderen laufen weiter)
    swallowTouch = true;
  }
  if (down) {
    if (sleepLvl > 0) swallowTouch = true;   // erste Berührung weckt nur auf
    wake();
  }
  if (swallowTouch) {
    if (!down) swallowTouch = false;
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  if (!remote) gestures(down);   // Patschen/Zoomen nur mit echten Fingern
  data->point.x = x;
  data->point.y = y;
  data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void begin() {
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  disp = lv_display_create(SCREEN_W, SCREEN_H);
  // Zeichenpuffer: 48 Zeilen bei 480 Breite (45 kB), bei breiteren Displays entsprechend weniger Zeilen, damit der
  // Rest des internen RAM für WLAN bleibt. Ein großer statt zwei halber: flushCb() kopiert sofort, ein zweiter Puffer
  // bringt nichts, aber mit doppelt so hohen Streifen muss LVGL die Kacheln nur halb so oft durchgehen.
  const uint32_t lines = 48 * 480 / SCREEN_W;
  size_t bytes = SCREEN_W * lines * 2;
  void *buf = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!buf) buf = heap_caps_malloc(bytes /= 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);   // zerstückelt: halb so groß
  if (!buf) buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  lv_display_set_buffers(disp, buf, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flushCb);
  Snap::begin((uint16_t *)buf, bytes / 2 / SCREEN_W);
  lv_display_add_event_cb(disp, [](lv_event_t *) { if (sw.measure) sw.frames++; }, LV_EVENT_RENDER_READY, nullptr);

  indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  lv_indev_set_long_press_time(indev, 600);

  loadTheme();
  lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(th.bg), 0);
  initTileStyles();
  setSetHandler(&setHandler);
  wake();
  Values::onChange([](const String &id, const String &v) {
    onValue(id, v);
    if (scrSaver && id == String(Layout::doc()["saver"]["state"] | "")) updateSaverValue();
  });
}

void loop() {
  static uint32_t lastSec = 0;
  if (svImg) {
    const lv_image_dsc_t *img = Slides::poll();
    if (img) {
      lv_image_set_src(svImg, img);
      lv_obj_remove_flag(svImg, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (fastLoop()) return;          // nur Pixel verschieben, alles andere wartet die paar Zehntelsekunden
  lv_timer_handler();
  pressTick(fast.want);
  if (fast.want && fastLoop()) return;
  pageSwipeEnd();
  if (tv && !sw.down && !sw.measure && !sleepLvl && lv_screen_active() == scrMain && !popupOpen() && !menuIsOpen() &&
      !Boot::active() && !Matrix::running()) {
    Snap::idle(curPage, pages.size(), fast.dir);
    if (fast.redrawAt && (int32_t)(millis() - fast.redrawAt) >= 0) { fast.redrawAt = 0; lv_obj_invalidate(tv); }
  }
  alarmTick();
  imageTick();
  if (millis() - lastSec >= 1000) {
    lastSec = millis();
    updateClock();
    updateSleep();
    tilesTick();
    chartsSecond();
    menuTick();
  }
}

void saverInfo(String &time, String &date, String &val, uint32_t &accent) {
  time = svTime ? lv_label_get_text(svTime) : "";
  date = svDate ? lv_label_get_text(svDate) : "";
  val = svVal ? lv_label_get_text(svVal) : "";
  accent = th.accent;
}

void closeOverlays() {
  closePopup();
  menuClose(false);
}

// neues picsum-Bild: nur den Hintergrund tauschen, ohne Neuaufbau
void backgroundChanged() {
  Snap::reset();
  updateBackground();
  if (bgObj) lv_obj_invalidate(bgObj);
}

void reloadAssets() {
  Assets::invalidate();
  rebuild();
}

}  // namespace Gui
