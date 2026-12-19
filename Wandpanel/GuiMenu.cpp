// Schnellmenü: von der Kopfzeile herunterziehen (oder antippen)
//   Helligkeit, Putzmodus, Bildschirm aus, WLAN, 4 Schnellkacheln, Status, Firmware-Update
#include "Gui.h"
#include "GuiInternal.h"
#include "Matrix.h"
#include "config.h"
#include "Board.h"
#include "Settings.h"
#include "Layout.h"
#include "Net.h"
#include "Link.h"
#include "Ota.h"
#include "Sd.h"
#include "Backup.h"
#include "Store.h"
#include <WiFi.h>
#include <time.h>

namespace Gui {

bool forcedOff = false;
uint32_t cleaningUntil = 0;

static lv_obj_t *menu = nullptr, *briS, *briLbl, *stWifi, *stIp, *stLink, *stFw, *stSd, *updBtn, *updLbl, *handleDot;
static bool open_ = false;
static lv_obj_t *cleanBox = nullptr, *cleanLbl;

static const int MENU_H = SCREEN_H;

// ---------------- Öffnen / Schließen ----------------
static void animY(void *obj, int32_t v) { lv_obj_set_y((lv_obj_t *)obj, v); }

bool menuIsOpen() { return open_; }

void menuOpen() {
  if (!menu || open_) return;
  open_ = true;
  closePopup();
  menuTick();
  lv_obj_remove_flag(menu, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(menu);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, menu);
  lv_anim_set_exec_cb(&a, animY);
  lv_anim_set_values(&a, lv_obj_get_y(menu), 0);
  lv_anim_set_duration(&a, 180);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

void menuClose(bool anim) {
  if (!menu || !open_) return;
  open_ = false;
  if (!anim) {
    lv_obj_set_y(menu, -MENU_H);
    lv_obj_add_flag(menu, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, menu);
  lv_anim_set_exec_cb(&a, animY);
  lv_anim_set_values(&a, lv_obj_get_y(menu), -MENU_H);
  lv_anim_set_duration(&a, 160);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_completed_cb(&a, [](lv_anim_t *) { if (!open_ && menu) lv_obj_add_flag(menu, LV_OBJ_FLAG_HIDDEN); });
  lv_anim_start(&a);
}

static void headerEvent(lv_event_t *e) {
  lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_GESTURE) {
    if (lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_BOTTOM) {
      lv_indev_wait_release(lv_indev_active());
      menuOpen();
    }
  } else if (c == LV_EVENT_SHORT_CLICKED) {
    menuOpen();
  }
}

static void menuEvent(lv_event_t *e) {
  lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_GESTURE && lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_TOP) {
    lv_indev_wait_release(lv_indev_active());   // kein Klick auf das Element unter dem Finger
    menuClose();
  }
}

// ---------------- Aktionen ----------------
static void briCb(lv_event_t *e) {
  int v = lv_slider_get_value(briS);
  lv_label_set_text_fmt(briLbl, "%d %%", v);
  settings.brightness = v;
  Board::setBacklight(v);
  if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
    settings.save();
    Board::panelResync();
  }
}

static void cleanTick(lv_timer_t *t) {
  int32_t left = (int32_t)(cleaningUntil - millis());
  if (left <= 0 || !cleanBox) {
    if (cleanBox) lv_obj_delete(cleanBox);
    cleanBox = nullptr;
    cleaningUntil = 0;
    lv_timer_delete(t);
    return;
  }
  lv_label_set_text_fmt(cleanLbl, "%d", (int)((left + 999) / 1000));
}

static void cleaningCb(lv_event_t *) { startCleaning(); }
static void matrixCb(lv_event_t *) {
  menuClose(false);
  Matrix::startAll(Matrix::defaults());   // für alle Geräte
}

void startCleaning() {
  if (cleanBox) return;
  menuClose(false);
  closePopup();
  cleaningUntil = millis() + 30000;
  cleanBox = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(cleanBox);
  lv_obj_set_size(cleanBox, SCREEN_W, SCREEN_H);
  lv_obj_set_style_bg_color(cleanBox, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(cleanBox, LV_OPA_COVER, 0);
  lv_obj_add_flag(cleanBox, LV_OBJ_FLAG_CLICKABLE);   // fängt alle Berührungen ab
  lv_obj_t *ic = mkLabel(cleanBox, &font_icon_40, iconGlyph("spray-bottle"));
  lv_obj_set_style_text_color(ic, lv_color_hex(th.accent), 0);
  lv_obj_align(ic, LV_ALIGN_CENTER, 0, -110);
  lv_obj_t *t = mkLabel(cleanBox, &font_text_28, "Putzmodus");
  lv_obj_set_style_text_color(t, lv_color_hex(0xe8eaed), 0);
  lv_obj_align(t, LV_ALIGN_CENTER, 0, -60);
  cleanLbl = mkLabel(cleanBox, &font_num_96, "30");
  lv_obj_set_style_text_color(cleanLbl, lv_color_hex(0xe8eaed), 0);
  lv_obj_align(cleanLbl, LV_ALIGN_CENTER, 0, 30);
  lv_obj_t *h = mkLabel(cleanBox, &font_text_20, "Touch ist gesperrt");
  lv_obj_set_style_text_color(h, lv_color_hex(0x9aa1a9), 0);
  lv_obj_align(h, LV_ALIGN_CENTER, 0, 110);
  lv_timer_create(cleanTick, 250, nullptr);
}

static void screenOffCb(lv_event_t *) {
  menuClose(false);
  forcedOff = true;   // updateSleep() schaltet die Beleuchtung aus, Berührung weckt auf
}

static void wifiCb(lv_event_t *) { askPin([]() { openWifi(); }); }
static void openSdUpdate();
static void updCb(lv_event_t *) {
  if (Ota::available()) askPin([]() { openUpdate(); });
  else if (Ota::sdAvailable()) askPin([]() { openSdUpdate(); });
  else Ota::requestCheck();
}

// ---------------- Aufbau ----------------
static lv_obj_t *mkActionBtn(lv_obj_t *parent, const char *icon, const char *txt, lv_event_cb_t cb) {
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_style_bg_color(b, lv_color_hex(th.btn), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(th.accent), LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 14, 0);
  lv_obj_set_style_text_color(b, lv_color_hex(th.text), 0);
  lv_obj_set_flex_grow(b, 1);
  lv_obj_set_height(b, 76);
  lv_obj_t *i = mkLabel(b, &font_icon_24, iconGlyph(icon));
  lv_obj_align(i, LV_ALIGN_TOP_MID, 0, 10);
  lv_obj_t *l = mkLabel(b, &font_text_16, txt);
  lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -10);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  return b;
}

static lv_obj_t *mkStatusLine(lv_obj_t *parent, const char *icon, int y) {
  lv_obj_t *i = mkLabel(parent, &font_icon_24, iconGlyph(icon));
  lv_obj_set_style_text_opa(i, 170, 0);
  lv_obj_set_pos(i, 0, y);
  lv_obj_t *l = mkLabel(parent, &font_text_16, "");
  lv_obj_set_pos(l, 34, y + 3);
  return l;
}

void menuBuild(lv_obj_t *scr, lv_obj_t *hdr) {
  open_ = false;
  // Kopfzeile: Tippen oder Herunterziehen öffnet das Menü
  lv_obj_add_flag(hdr, LV_OBJ_FLAG_CLICKABLE);
  // Gesten nicht an den Bildschirm weiterreichen, sondern hier auswerten
  lv_obj_remove_flag(hdr, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(hdr, headerEvent, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(hdr, headerEvent, LV_EVENT_SHORT_CLICKED, nullptr);
  // kleiner Griff unten an der Kopfzeile, Punkt bei verfügbarem Update
  lv_obj_t *grip = lv_obj_create(hdr);
  lv_obj_remove_style_all(grip);
  lv_obj_set_size(grip, 36, 4);
  lv_obj_set_style_radius(grip, 2, 0);
  lv_obj_set_style_bg_color(grip, lv_color_hex(th.text), 0);
  lv_obj_set_style_bg_opa(grip, 70, 0);
  lv_obj_align(grip, LV_ALIGN_BOTTOM_MID, 0, -3);
  handleDot = lv_obj_create(hdr);
  lv_obj_remove_style_all(handleDot);
  lv_obj_set_size(handleDot, 8, 8);
  lv_obj_set_style_radius(handleDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(handleDot, lv_color_hex(th.accent), 0);
  lv_obj_set_style_bg_opa(handleDot, LV_OPA_COVER, 0);
  lv_obj_align(handleDot, LV_ALIGN_BOTTOM_MID, 26, -1);
  lv_obj_add_flag(handleDot, LV_OBJ_FLAG_HIDDEN);

  menu = lv_obj_create(scr);
  lv_obj_remove_style_all(menu);
  lv_obj_set_size(menu, SCREEN_W, MENU_H);
  lv_obj_set_pos(menu, 0, -MENU_H);
  lv_obj_set_style_bg_color(menu, lv_color_hex(th.light ? 0xf4f5f7 : 0x1b1e24), 0);
  lv_obj_set_style_bg_opa(menu, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(menu, lv_color_hex(th.text), 0);
  lv_obj_set_style_pad_all(menu, 16, 0);
  lv_obj_add_flag(menu, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(menu, LV_OBJ_FLAG_HIDDEN);
  lv_obj_remove_flag(menu, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(menu, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(menu, menuEvent, LV_EVENT_GESTURE, nullptr);

  // Helligkeit
  lv_obj_t *s1 = mkLabel(menu, &font_icon_24, iconGlyph("brightness-5"));
  lv_obj_set_pos(s1, 0, 6);
  briS = lv_slider_create(menu);
  lv_obj_set_size(briS, SCREEN_W - 150, 16);
  lv_obj_set_pos(briS, 40, 10);
  lv_slider_set_range(briS, 5, 100);
  lv_slider_set_value(briS, settings.brightness, LV_ANIM_OFF);
  lv_obj_set_ext_click_area(briS, 16);
  lv_obj_set_style_bg_color(briS, lv_color_hex(th.btn), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(briS, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(briS, lv_color_hex(th.accent), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(briS, lv_color_hex(0xffffff), LV_PART_KNOB);
  lv_obj_set_style_pad_all(briS, 7, LV_PART_KNOB);
  lv_obj_remove_flag(briS, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(briS, briCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(briS, briCb, LV_EVENT_RELEASED, nullptr);
  briLbl = mkLabel(menu, &font_text_20, "");
  lv_label_set_text_fmt(briLbl, "%d %%", settings.brightness);
  lv_obj_align(briLbl, LV_ALIGN_TOP_RIGHT, 0, 4);

  // Aktionen
  lv_obj_t *row = lv_obj_create(menu);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, SCREEN_W - 32, 76);
  lv_obj_set_pos(row, 0, 50);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 8, 0);
  mkActionBtn(row, "spray-bottle", "Putzmodus", cleaningCb);
  mkActionBtn(row, "monitor-off", "Display aus", screenOffCb);
  mkActionBtn(row, "weather-rainy", "Matrix", matrixCb);
  mkActionBtn(row, "wifi-cog", "WLAN", wifiCb);

  // Schnellkacheln (aus layout.quick)
  lv_obj_t *qt = lv_obj_create(menu);
  lv_obj_remove_style_all(qt);
  lv_obj_set_size(qt, SCREEN_W - 32 + 16, 100);
  lv_obj_set_pos(qt, -8, 138);
  lv_obj_remove_flag(qt, LV_OBJ_FLAG_SCROLLABLE);
  JsonArray q = Layout::doc()["quick"]["tiles"];
  if (q.size()) {
    const int gap = 8, cw = (SCREEN_W - 32 - 3 * gap) / 4;
    for (JsonObject t : q) buildTile(qt, t, cw, 96, gap, 0);
  } else {
    lv_obj_t *h = mkLabel(qt, &font_text_16, "Schnellkacheln im Designer festlegen (Seite \"Schnellmenü\")");
    lv_obj_set_style_text_opa(h, 130, 0);
    lv_obj_center(h);
  }

  // Status
  lv_obj_t *st = lv_obj_create(menu);
  lv_obj_remove_style_all(st);
  lv_obj_set_size(st, SCREEN_W - 32, 200);
  lv_obj_set_pos(st, 0, 246);
  lv_obj_set_style_bg_color(st, lv_color_hex(th.tile), 0);
  lv_obj_set_style_bg_opa(st, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(st, 14, 0);
  lv_obj_set_style_pad_all(st, 14, 0);
  lv_obj_remove_flag(st, LV_OBJ_FLAG_SCROLLABLE);
  stWifi = mkStatusLine(st, "wifi", 0);
  stIp = mkStatusLine(st, "lan-connect", 30);
  stLink = mkStatusLine(st, "link-variant", 60);
  stSd = mkStatusLine(st, HAS_SD ? "sd" : "monitor", 90);
  stFw = mkStatusLine(st, "information-outline", 120);
  updBtn = lv_button_create(st);
  lv_obj_remove_style_all(updBtn);
  lv_obj_set_size(updBtn, 150, 40);
  lv_obj_align(updBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 4);
  lv_obj_set_style_radius(updBtn, 10, 0);
  lv_obj_set_style_bg_opa(updBtn, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(updBtn, lv_color_hex(th.btn), 0);
  lv_obj_set_style_bg_opa(updBtn, 180, LV_STATE_PRESSED);
  updLbl = mkLabel(updBtn, &font_text_16, "Jetzt prüfen");
  lv_obj_center(updLbl);
  lv_obj_add_event_cb(updBtn, updCb, LV_EVENT_CLICKED, nullptr);

  // Griff unten
  lv_obj_t *hb = lv_obj_create(menu);
  lv_obj_remove_style_all(hb);
  lv_obj_set_size(hb, 60, 5);
  lv_obj_set_style_radius(hb, 3, 0);
  lv_obj_set_style_bg_color(hb, lv_color_hex(th.text), 0);
  lv_obj_set_style_bg_opa(hb, 90, 0);
  lv_obj_align(hb, LV_ALIGN_BOTTOM_MID, 0, -6);
}

// ---------------- Laufend aktualisieren ----------------
void menuTick() {
  if (!menu) return;
  bool upd = Ota::available();
  if (upd || Ota::sdAvailable()) lv_obj_remove_flag(handleDot, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(handleDot, LV_OBJ_FLAG_HIDDEN);
  if (!open_) return;
  String w = Net::connected() ? WiFi.SSID() + "   " + String(Net::rssi()) + " dBm" : Net::apActive() ? String("Einrichtungs-WLAN ") + Net::apSsid() : String("nicht verbunden");
  lv_label_set_text(stWifi, w.c_str());
  String ip = Net::ip() + "   " + settings.effectiveHostname() + ".local";
  lv_label_set_text(stIp, ip.c_str());
  lv_label_set_text(stLink, Link::adapterConnected() ? "ioBroker-Adapter verbunden" : "ioBroker-Adapter nicht verbunden");
  bool sdUpd = !upd && Ota::sdAvailable();
  String fw = String("Firmware ") + FW_VERSION;
  if (upd) fw += "  ·  " + Ota::latestVersion() + " verfügbar";
  else if (sdUpd) fw += "  ·  " + Ota::sdVersion() + " auf SD-Karte";
  lv_label_set_text(stFw, fw.c_str());
  lv_obj_set_style_text_color(stFw, lv_color_hex(upd || sdUpd ? th.accent : th.text), 0);
  if (Sd::mounted()) {
    char b[64];
    snprintf(b, sizeof(b), "SD-Karte %.1f GB, %.1f GB belegt", Sd::total() / 1e9, Sd::used() / 1e9);
    lv_label_set_text(stSd, b);
  } else {
    lv_label_set_text(stSd, HAS_SD ? "keine SD-Karte" : BOARD_NAME);
  }
  upd = upd || sdUpd;
  lv_label_set_text(updLbl, upd ? "Update installieren" : Ota::busy() ? "prüfe …" : "Jetzt prüfen");
  lv_obj_set_style_bg_color(updBtn, lv_color_hex(upd ? th.accent : th.btn), 0);
  lv_obj_set_style_text_color(updBtn, lv_color_hex(upd ? th.onText : th.text), 0);
  lv_slider_set_value(briS, settings.brightness, LV_ANIM_OFF);
  lv_label_set_text_fmt(briLbl, "%d %%", settings.brightness);
}

// ---------------- PIN ----------------
// Tastenfeld über den ganzen Bildschirm. Die Tasten reagieren schon beim Aufsetzen des Fingers, dann geht beim
// schnellen Tippen nichts verloren. Punkte für die eingegebenen Stellen nur auf Wunsch (settings.pinDots).
static std::function<void()> pinOk;
static std::function<String(const String &)> pinCheck;
static lv_obj_t *pinMsg = nullptr, *pinRow = nullptr;
static String pinIn;
static uint32_t pinLast = 0;

void pinPadClosed() {
  pinMsg = pinRow = nullptr;
  pinIn = "";
}
void pinPadTick() {
  if (pinMsg && millis() - pinLast > 30000) closePopup();
}

static void pinShow() {
  if (!pinRow) return;
  for (int i = 0; i < 8; i++) {
    lv_obj_t *d = lv_obj_get_child(pinRow, i);
    if (i < (int)pinIn.length()) lv_obj_remove_flag(d, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
  }
}

static void pinKey(lv_event_t *e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);   // 0–9 Ziffer, 10 löschen, 11 OK
  pinLast = millis();
  feedback();
  if (k < 11) {
    if (k < 10 && pinIn.length() < 8) pinIn += String(k);
    if (k == 10 && pinIn.length()) pinIn.remove(pinIn.length() - 1);
    lv_label_set_text(pinMsg, "");
    pinShow();
    return;
  }
  String msg = pinCheck(pinIn);
  if (!msg.length()) {
    auto f = pinOk;
    closePopup();
    if (f) f();
    return;
  }
  pinIn = "";
  pinShow();
  lv_label_set_text(pinMsg, msg.c_str());
}

void askPin(std::function<void()> ok) {
  if (!settings.menuPin.length()) { ok(); return; }
  pinPad("PIN eingeben", [](const String &p) { return p == settings.menuPin ? String("") : String("PIN falsch"); }, ok);
}

void pinPad(const char *title, std::function<String(const String &)> check, std::function<void()> ok) {
  lv_obj_t *box = popupBox(SCREEN_W, SCREEN_H);
  lv_obj_set_style_radius(box, 0, 0);
  lv_obj_set_style_pad_all(box, 0, 0);
  lv_obj_set_style_bg_color(box, lv_color_hex(th.bg), 0);
  pinOk = ok;
  pinCheck = check;
  pinIn = "";
  pinLast = millis();

  // breites Display: Text und Abbrechen links, Tasten rechts; sonst alles untereinander
  const bool wide = SCREEN_W >= 700;
  const int gap = 8, side = 264;
  int x0 = 10, y0 = settings.pinDots ? 102 : 70, w = SCREEN_W - 20;
  if (wide) { x0 = side + 12; y0 = 12; w = SCREEN_W - x0 - 12; }
  const int kw = (w - 2 * gap) / 3, kh = (SCREEN_H - (wide ? 12 : 10) - y0 - 3 * gap) / 4;

  const int tw = wide ? side - 24 : SCREEN_W - 112;
  lv_obj_t *t = mkLabel(box, wide ? &font_text_28 : &font_text_20, title);
  lv_obj_set_width(t, tw);
  if (!wide) lv_obj_set_height(t, lv_font_get_line_height(&font_text_20));
  lv_label_set_long_mode(t, wide ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_pos(t, 16, wide ? 22 : 10);
  pinMsg = mkLabel(box, wide ? &font_text_20 : &font_text_16, "");
  lv_obj_set_width(pinMsg, tw);
  lv_obj_set_style_text_color(pinMsg, lv_color_hex(th.red), 0);
  lv_obj_set_pos(pinMsg, 16, wide ? 190 : 38);

  pinRow = nullptr;
  if (settings.pinDots) {
    pinRow = lv_obj_create(box);
    lv_obj_remove_style_all(pinRow);
    lv_obj_remove_flag(pinRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(pinRow, wide ? side - 24 : SCREEN_W, 20);
    lv_obj_set_pos(pinRow, wide ? 16 : 0, wide ? 150 : 72);
    lv_obj_set_flex_flow(pinRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pinRow, wide ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(pinRow, 12, 0);
    for (int i = 0; i < 8; i++) {
      lv_obj_t *d = lv_obj_create(pinRow);
      lv_obj_remove_style_all(d);
      lv_obj_set_size(d, 16, 16);
      lv_obj_set_style_radius(d, 8, 0);
      lv_obj_set_style_bg_color(d, lv_color_hex(th.text), 0);
      lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    pinShow();
  }

  lv_obj_t *x = popupBtn(box, wide ? "Abbrechen" : "", false, popupCloseCb);
  if (wide) {
    lv_obj_set_size(x, side - 24, 84);
    lv_obj_align(x, LV_ALIGN_BOTTOM_LEFT, 16, -12);
  } else {
    lv_obj_set_size(x, 76, 54);
    lv_obj_align(x, LV_ALIGN_TOP_RIGHT, -10, 8);
    lv_obj_center(mkLabel(x, &font_icon_24, iconGlyph("close")));
  }

  static const uint8_t KEYS[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11};
  for (int i = 0; i < 12; i++) {
    const int k = KEYS[i];
    lv_obj_t *b = lv_button_create(box);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, kw, kh);
    lv_obj_set_pos(b, x0 + (i % 3) * (kw + gap), y0 + (i / 3) * (kh + gap));
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(k == 11 ? th.accent : th.btn), 0);
    lv_obj_set_style_text_color(b, lv_color_hex(k == 11 ? th.onText : th.text), 0);
    // sichtbare Reaktion auf jeden Druck, auch ohne Punkte
    lv_obj_set_style_bg_color(b, lv_color_hex(k == 11 ? th.btn : th.accent), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(b, lv_color_hex(k == 11 ? th.text : th.onText), LV_STATE_PRESSED);
    char txt[2] = {(char)('0' + k), 0};
    lv_obj_center(k < 10 ? mkLabel(b, &font_num_48, txt)
                         : mkLabel(b, &font_icon_40, iconGlyph(k == 10 ? "backspace-outline" : "check")));
    lv_obj_add_event_cb(b, pinKey, k == 11 ? LV_EVENT_CLICKED : LV_EVENT_PRESSED, (void *)(intptr_t)k);
  }
}

// ---------------- Firmware-Update ----------------
static void doUpdate(lv_event_t *) {
  closePopup();
  menuClose(false);
  Ota::requestInstall();
}

void openUpdate() {
  lv_obj_t *box = popupBox(440, 360);
  String t = "Update auf " + Ota::latestVersion();
  lv_obj_t *l = mkLabel(box, &font_text_20, t.c_str());
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
  String n = Ota::releaseNotes();
  n.replace("\r", "");
  if (n.length() > 300) n = n.substring(0, 300) + " …";
  lv_obj_t *nl = mkLabel(box, &font_text_16, n.c_str());
  lv_obj_set_width(nl, 404);
  lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_opa(nl, 190, 0);
  lv_obj_align(nl, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_t *hint = mkLabel(box, &font_text_16, "Das Panel startet danach neu.");
  lv_obj_set_style_text_opa(hint, 140, 0);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 0, -64);
  lv_obj_t *no = popupBtn(box, "Später", false, popupCloseCb);
  lv_obj_set_width(no, 160);
  lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *ok = popupBtn(box, "Installieren", true, doUpdate);
  lv_obj_set_width(ok, 200);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// Update von der SD-Karte
static void doSdUpdate(lv_event_t *) {
  closePopup();
  menuClose(false);
  Ota::requestSdInstall(Ota::sdPath());
}

static void openSdUpdate() {
  String p = Ota::sdPath();
  String t = "Firmware " + Ota::sdVersion() + " von der SD-Karte installieren?\n" + p.substring(p.lastIndexOf('/') + 1) +
             "\n\nDas Panel startet danach neu.";
  lv_obj_t *box = popupBox(420, 250);
  lv_obj_t *l = mkLabel(box, &font_text_20, t.c_str());
  lv_obj_set_width(l, 384);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_t *no = popupBtn(box, "Später", false, popupCloseCb);
  lv_obj_set_width(no, 160);
  lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *ok = popupBtn(box, "Installieren", true, doSdUpdate);
  lv_obj_set_width(ok, 200);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// ---------------- Sicherung beim ersten Start übernehmen ----------------
static String restoreName;

static void doRestore(lv_event_t *) {
  closePopup();
  progress("Sicherung wird übernommen", 30);
  String err;
  if (Backup::restore(restoreName, Backup::Options(), err)) {
    progress("Fertig – Neustart", 100);
    delay(800);
    ESP.restart();
  }
  progress("", -1);
  toast("Übernehmen fehlgeschlagen: " + err, 5000);
}

void offerRestore() {
  // nur bei einem frischen Panel: kein WLAN eingerichtet und noch kein eigenes Layout
  if (!Sd::mounted() || settings.ssid.length() || Layout::customized()) return;
  restoreName = Backup::newest();
  if (!restoreName.length()) return;
  JsonDocument info;
  Backup::readInfo(restoreName, info);
  String when = "";
  long long ts = info["time"] | 0LL;
  if (ts) {
    time_t t = (time_t)ts;
    struct tm tm;
    localtime_r(&t, &tm);
    char b[32];
    strftime(b, sizeof(b), "%d.%m.%Y %H:%M", &tm);
    when = String(" vom ") + b;
  }
  String txt = "Auf der SD-Karte liegt eine Sicherung von \"" + String(info["name"] | "Wandpanel") + "\"" + when +
               ".\n\nEinstellungen, WLAN und Seiten übernehmen?";
  lv_obj_t *box = popupBox(420, 260);
  lv_obj_t *l = mkLabel(box, &font_text_20, txt.c_str());
  lv_obj_set_width(l, 384);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_t *no = popupBtn(box, "Nein", false, popupCloseCb);
  lv_obj_set_width(no, 160);
  lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *ok = popupBtn(box, "Übernehmen", true, doRestore);
  lv_obj_set_width(ok, 200);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// Dasselbe mit einer Sicherung aus dem ioBroker-Adapter: er spielt sie selbst ein und startet das Panel neu
static int storeId = 0;

static void doStoreRestore(lv_event_t *) {
  closePopup();
  progress("Sicherung wird übernommen", 1);
  Store::requestRestore(storeId);
}

void offerStoreRestore(int id, const String &name, uint32_t ts, bool same) {
  static bool asked = false;   // je Start nur einmal fragen
  if (asked || popupOpen() || Layout::customized()) return;
  asked = true;
  wake();
  storeId = id;
  String when;
  if (ts) {
    time_t t = (time_t)ts;
    struct tm tm;
    localtime_r(&t, &tm);
    char b[32];
    strftime(b, sizeof(b), "%d.%m.%Y %H:%M", &tm);
    when = String(" vom ") + b;
  }
  String txt = "In ioBroker liegt eine Sicherung " + String(same ? "dieses Panels" : "von \"" + name + "\"") + when +
               ".\n\nEinstellungen und Seiten übernehmen?";
  lv_obj_t *box = popupBox(420, 260);
  lv_obj_t *l = mkLabel(box, &font_text_20, txt.c_str());
  lv_obj_set_width(l, 384);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_t *no = popupBtn(box, "Nein", false, popupCloseCb);
  lv_obj_set_width(no, 160);
  lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *ok = popupBtn(box, "Übernehmen", true, doStoreRestore);
  lv_obj_set_width(ok, 200);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// ---------------- WLAN ----------------
static lv_obj_t *wList = nullptr, *wInfo, *wTa;
static std::vector<Net::Found> found;
static String chosen;
static lv_timer_t *wTimer = nullptr;
static lv_font_t kbFont;   // Text-Schrift, Tastatur-Symbole kommen aus Montserrat

static void stopWTimer() {
  if (wTimer) lv_timer_delete(wTimer);
  wTimer = nullptr;
}

static void showPassword(const String &ssid);
static void startConnect(const String &pass);

static void netClicked(lv_event_t *e) {
  size_t i = (size_t)lv_event_get_user_data(e);
  if (i >= found.size()) return;
  chosen = found[i].ssid;
  if (found[i].open) startConnect("");
  else showPassword(chosen);
}

static void scanPoll(lv_timer_t *) {
  if (!popupOpen() || !wList || !lv_obj_is_valid(wList)) { stopWTimer(); return; }
  if (!Net::scanDone(found)) return;
  stopWTimer();
  lv_obj_clean(wList);
  lv_label_set_text(wInfo, found.empty() ? "Keine Netze gefunden" : "Netz auswählen:");
  for (size_t i = 0; i < found.size() && i < 20; i++) {
    int r = found[i].rssi;
    const char *ic = r > -55 ? "wifi-strength-4" : r > -67 ? "wifi-strength-3" : r > -78 ? "wifi-strength-2" : "wifi-strength-1";
    lv_obj_t *b = lv_button_create(wList);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, lv_pct(100), 48);
    lv_obj_set_style_bg_color(b, lv_color_hex(found[i].ssid == WiFi.SSID() ? th.accent : th.btn), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(b, lv_color_hex(found[i].ssid == WiFi.SSID() ? th.onText : th.text), 0);
    lv_obj_set_style_bg_opa(b, 170, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_t *il = mkLabel(b, &font_icon_24, iconGlyph(ic));
    lv_obj_align(il, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_t *nl = mkLabel(b, &font_text_20, found[i].ssid.c_str());
    lv_obj_set_width(nl, 290);
    lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(nl, LV_ALIGN_LEFT_MID, 44, 0);
    if (!found[i].open) {
      lv_obj_t *lk = mkLabel(b, &font_icon_24, iconGlyph("lock-outline"));
      lv_obj_set_style_text_opa(lk, 130, 0);
      lv_obj_align(lk, LV_ALIGN_RIGHT_MID, -10, 0);
    }
    lv_obj_add_event_cb(b, netClicked, LV_EVENT_CLICKED, (void *)i);
  }
}

static void rescanCb(lv_event_t *) {
  lv_label_set_text(wInfo, "Suche Netze …");
  lv_obj_clean(wList);
  Net::scanStart();
  stopWTimer();
  wTimer = lv_timer_create(scanPoll, 300, nullptr);
}

void openWifi() {
  menuClose(false);
  stopWTimer();
  lv_obj_t *box = popupBox(460, 460);
  lv_obj_t *t = mkLabel(box, &font_text_20, "WLAN");
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
  String cur = Net::connected() ? "verbunden mit " + WiFi.SSID() : String("nicht verbunden");
  lv_obj_t *c = mkLabel(box, &font_text_16, cur.c_str());
  lv_obj_set_style_text_opa(c, 160, 0);
  lv_obj_align(c, LV_ALIGN_TOP_RIGHT, 0, 4);
  wInfo = mkLabel(box, &font_text_16, "Suche Netze …");
  lv_obj_align(wInfo, LV_ALIGN_TOP_LEFT, 0, 34);
  wList = lv_obj_create(box);
  lv_obj_remove_style_all(wList);
  lv_obj_set_size(wList, 424, 284);
  lv_obj_align(wList, LV_ALIGN_TOP_LEFT, 0, 60);
  lv_obj_set_flex_flow(wList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(wList, 6, 0);
  lv_obj_set_scrollbar_mode(wList, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_t *re = popupBtn(box, "Neu suchen", false, rescanCb);
  lv_obj_set_width(re, 180);
  lv_obj_align(re, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *cl = popupBtn(box, "Schließen", true, popupCloseCb);
  lv_obj_set_width(cl, 180);
  lv_obj_align(cl, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  rescanCb(nullptr);
}

// Deutsche Tastatur (QWERTZ mit Umlauten)
#define KB_F ((lv_buttonmatrix_ctrl_t)(LV_KEYBOARD_CTRL_BUTTON_FLAGS | 2))
#define K1 ((lv_buttonmatrix_ctrl_t)1)
#define K6 ((lv_buttonmatrix_ctrl_t)6)
static const char *KB_LOWER[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "ß", LV_SYMBOL_BACKSPACE, "\n",
                                 "q", "w", "e", "r", "t", "z", "u", "i", "o", "p", "ü", "\n",
                                 "a", "s", "d", "f", "g", "h", "j", "k", "l", "ö", "ä", "\n",
                                 "ABC", "y", "x", "c", "v", "b", "n", "m", ",", ".", "-", "\n",
                                 "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""};
static const char *KB_UPPER[] = {"!", "\"", "§", "$", "%", "&", "/", "(", ")", "=", "?", LV_SYMBOL_BACKSPACE, "\n",
                                 "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "Ü", "\n",
                                 "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ö", "Ä", "\n",
                                 "abc", "Y", "X", "C", "V", "B", "N", "M", ";", ":", "_", "\n",
                                 "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""};
static const char *KB_SPEC[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "+", LV_SYMBOL_BACKSPACE, "\n",
                                "@", "#", "€", "*", "~", "'", "<", ">", "|", "^", "°", "\n",
                                "{", "}", "[", "]", "\\", "`", "´", "=", "?", "!", "&", "\n",
                                "abc", "%", "$", "/", "(", ")", "\"", ",", ".", "-", "_", "\n",
                                "ABC", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""};
static const lv_buttonmatrix_ctrl_t KB_CTRL[] = {
    K1, K1, K1, K1, K1, K1, K1, K1, K1, K1, K1, KB_F,
    K1, K1, K1, K1, K1, K1, K1, K1, K1, K1, K1,
    K1, K1, K1, K1, K1, K1, K1, K1, K1, K1, K1,
    KB_F, K1, K1, K1, K1, K1, K1, K1, K1, K1, K1,
    KB_F, KB_F, K6, KB_F, KB_F};

static void kbEvent(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_READY) startConnect(lv_textarea_get_text(wTa));
}

static void backToList(lv_event_t *) { openWifi(); }

static void showPw(lv_event_t *e) {
  lv_obj_t *b = (lv_obj_t *)lv_event_get_target(e);
  bool hidden = lv_textarea_get_password_mode(wTa);
  lv_textarea_set_password_mode(wTa, !hidden);
  lv_label_set_text(lv_obj_get_child(b, 0), hidden ? "verbergen" : "zeigen");
}

static void showPassword(const String &ssid) {
  stopWTimer();
  wList = nullptr;
  lv_obj_t *box = popupBox(SCREEN_W, SCREEN_H);
  lv_obj_set_style_radius(box, 0, 0);
  lv_obj_set_style_pad_all(box, 10, 0);
  String t = "Passwort für " + ssid;
  lv_obj_t *tl = mkLabel(box, &font_text_20, t.c_str());
  lv_obj_set_width(tl, SCREEN_W - 150);
  lv_label_set_long_mode(tl, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 4, 8);
  lv_obj_t *back = popupBtn(box, "Zurück", false, backToList);
  lv_obj_set_size(back, 110, 42);
  lv_obj_align(back, LV_ALIGN_TOP_RIGHT, 0, 0);
  wTa = lv_textarea_create(box);
  lv_textarea_set_one_line(wTa, true);
  lv_textarea_set_password_mode(wTa, true);
  lv_textarea_set_max_length(wTa, 63);
  lv_obj_set_style_text_font(wTa, &font_text_20, 0);
  lv_obj_set_size(wTa, SCREEN_W - 150, 48);
  lv_obj_align(wTa, LV_ALIGN_TOP_LEFT, 0, 56);
  lv_obj_t *sh = popupBtn(box, "zeigen", false, showPw);
  lv_obj_set_size(sh, 120, 48);
  lv_obj_align(sh, LV_ALIGN_TOP_RIGHT, 0, 56);
  kbFont = font_text_20;
  kbFont.fallback = &lv_font_montserrat_20;
  lv_obj_t *kb = lv_keyboard_create(box);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, KB_LOWER, KB_CTRL);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, KB_UPPER, KB_CTRL);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, KB_SPEC, KB_CTRL);
  lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_keyboard_set_textarea(kb, wTa);
  lv_obj_set_size(kb, SCREEN_W - 20, 300);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_text_font(kb, &kbFont, 0);
  lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_color(kb, lv_color_hex(th.btn), LV_PART_ITEMS);
  lv_obj_set_style_text_color(kb, lv_color_hex(th.text), LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kb, lv_color_hex(th.accent), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(kb, lv_color_hex(th.onText), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_add_event_cb(kb, kbEvent, LV_EVENT_READY, nullptr);
}

static lv_obj_t *cLbl;
static void connPoll(lv_timer_t *) {
  if (!popupOpen() || !lv_obj_is_valid(cLbl)) { stopWTimer(); return; }
  uint8_t s = Net::testState();
  if (s == 1) return;
  stopWTimer();
  lv_obj_t *box = lv_obj_get_parent(cLbl);
  if (s == 2) {
    String t = "Verbunden mit " + chosen + "\nIP " + Net::ip();
    lv_label_set_text(cLbl, t.c_str());
    lv_obj_t *ok = popupBtn(box, "Fertig", true, popupCloseCb);
    lv_obj_set_width(ok, 160);
    lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  } else {
    lv_label_set_text(cLbl, "Verbindung fehlgeschlagen.\nDas bisherige Netz bleibt eingestellt.");
    lv_obj_t *again = popupBtn(box, "Nochmal", false, [](lv_event_t *) { showPassword(chosen); });
    lv_obj_set_width(again, 160);
    lv_obj_align(again, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t *cl = popupBtn(box, "Schließen", true, popupCloseCb);
    lv_obj_set_width(cl, 160);
    lv_obj_align(cl, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  }
}

static void startConnect(const String &pass) {
  stopWTimer();
  wList = nullptr;
  lv_obj_t *box = popupBox(400, 240);
  String t = "Verbinde mit " + chosen + " …";
  cLbl = mkLabel(box, &font_text_20, t.c_str());
  lv_obj_set_width(cLbl, 364);
  lv_label_set_long_mode(cLbl, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_align(cLbl, LV_ALIGN_TOP_LEFT, 0, 10);
  Net::testConnect(chosen, pass);
  wTimer = lv_timer_create(connPoll, 300, nullptr);
}

}  // namespace Gui
