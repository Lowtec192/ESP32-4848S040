// Fenster über der Oberfläche: Bestätigung, Farbwahl, Rollladen-Position
#include "Gui.h"
#include "GuiInternal.h"
#include "config.h"
#include "Values.h"
#include "Store.h"
#include <time.h>
#include <math.h>

namespace Gui {

static lv_obj_t *overlay = nullptr;
static std::function<void()> pendingYes;
static size_t popTile = 0;
static lv_obj_t *swatch, *hueS, *satS, *ctS, *posS, *posLbl;

bool popupOpen() { return overlay != nullptr; }

static lv_obj_t *thBox = nullptr;   // Thermostat-Fenster (unten)
static lv_obj_t *cpBox = nullptr;   // Diagramm-Fenster (unten)
static lv_obj_t *wpBox = nullptr;   // Farbkreis-Fenster (unten)
void closePopup() {
  if (overlay) lv_obj_delete(overlay);
  overlay = nullptr;
  thBox = nullptr;
  cpBox = nullptr;
  wpBox = nullptr;
  alarmPopupClosed();
  pinPadClosed();
  pendingYes = nullptr;
}

static void overlayClicked(lv_event_t *e) {
  if (lv_event_get_target(e) == overlay) closePopup();   // Klick neben das Fenster schließt es
}

lv_obj_t *popupBox(int w, int h) {
  closePopup();
  overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(overlay);
  lv_obj_set_size(overlay, SCREEN_W, SCREEN_H);
  lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(overlay, 150, 0);
  lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(overlay, overlayClicked, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *box = lv_obj_create(overlay);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, w, h);
  lv_obj_center(box);
  lv_obj_set_style_bg_color(box, lv_color_hex(th.light ? 0xffffff : 0x2b303a), 0);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(box, 16, 0);
  lv_obj_set_style_pad_all(box, 18, 0);
  lv_obj_set_style_shadow_width(box, 30, 0);
  lv_obj_set_style_shadow_opa(box, 120, 0);
  lv_obj_set_style_text_color(box, lv_color_hex(th.text), 0);
  lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);   // Klicks im Fenster nicht an das Overlay geben
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  return box;
}

lv_obj_t *popupBtn(lv_obj_t *parent, const char *txt, bool primary, lv_event_cb_t cb) {
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_style_bg_color(b, lv_color_hex(primary ? th.accent : th.btn), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(b, 10, 0);
  lv_obj_set_style_text_color(b, lv_color_hex(primary ? th.onText : th.text), 0);
  lv_obj_set_style_bg_opa(b, 200, LV_STATE_PRESSED);
  lv_obj_set_height(b, 52);
  lv_obj_t *l = mkLabel(b, &font_text_20, txt);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  return b;
}

void popupCloseCb(lv_event_t *) { closePopup(); }

lv_obj_t *popupSlider(lv_obj_t *parent, int w, int32_t mn, int32_t mx, lv_event_cb_t cb) {
  lv_obj_t *s = lv_slider_create(parent);
  lv_obj_set_size(s, w, 22);
  lv_slider_set_range(s, mn, mx);
  lv_obj_set_ext_click_area(s, 14);
  lv_obj_set_style_bg_color(s, lv_color_hex(th.btn), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s, lv_color_hex(th.accent), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s, lv_color_hex(0xffffff), LV_PART_KNOB);
  lv_obj_set_style_border_color(s, lv_color_hex(0x000000), LV_PART_KNOB);
  lv_obj_set_style_border_opa(s, 60, LV_PART_KNOB);
  lv_obj_set_style_border_width(s, 1, LV_PART_KNOB);
  lv_obj_set_style_pad_all(s, 7, LV_PART_KNOB);
  lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, nullptr);
  return s;
}

// ---------------- Bestätigung ----------------
static void yesCb(lv_event_t *) {
  auto f = pendingYes;
  closePopup();
  if (f) f();
}

void confirm(const String &text, std::function<void()> yes) {
  lv_obj_t *box = popupBox(380, 220);
  pendingYes = yes;
  lv_obj_t *l = mkLabel(box, &font_text_20, text.c_str());
  lv_obj_set_width(l, 344);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 8);
  lv_obj_t *no = popupBtn(box, "Abbrechen", false, popupCloseCb);
  lv_obj_set_width(no, 160);
  lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *ok = popupBtn(box, "Ja", true, yesCb);
  lv_obj_set_width(ok, 160);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// ---------------- Farbwahl ----------------
static lv_image_dsc_t rainbowDsc;
static uint16_t *rainbowPx = nullptr;
static const int RB_W = 360, RB_H = 22;

uint32_t hsv2rgb(float h, float s, float v) {
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c, r, g, b;
  if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; }
  else if (h < 180) { r = 0; g = c; b = x; } else if (h < 240) { r = 0; g = x; b = c; }
  else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
  return ((uint32_t)lroundf((r + m) * 255) << 16) | ((uint32_t)lroundf((g + m) * 255) << 8) | (uint32_t)lroundf((b + m) * 255);
}

void rgb2hs(uint32_t rgb, float &h, float &s) {
  float r = ((rgb >> 16) & 255) / 255.0f, g = ((rgb >> 8) & 255) / 255.0f, b = (rgb & 255) / 255.0f;
  float mx = max(r, max(g, b)), mn = min(r, min(g, b)), d = mx - mn;
  h = 0;
  if (d > 0) {
    if (mx == r) h = 60 * fmodf((g - b) / d, 6);
    else if (mx == g) h = 60 * ((b - r) / d + 2);
    else h = 60 * ((r - g) / d + 4);
  }
  if (h < 0) h += 360;
  s = mx > 0 ? d / mx : 0;
}

static const lv_image_dsc_t *rainbow() {
  if (!rainbowPx) {
    rainbowPx = (uint16_t *)heap_caps_malloc(RB_W * RB_H * 2, MALLOC_CAP_SPIRAM);
    for (int x = 0; x < RB_W; x++) {
      lv_color_t c = lv_color_hex(hsv2rgb(x * 360.0f / RB_W, 1, 1));
      uint16_t px = lv_color_to_u16(c);
      for (int y = 0; y < RB_H; y++) rainbowPx[y * RB_W + x] = px;
    }
    memset(&rainbowDsc, 0, sizeof(rainbowDsc));
    rainbowDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    rainbowDsc.header.cf = LV_COLOR_FORMAT_RGB565;
    rainbowDsc.header.w = RB_W;
    rainbowDsc.header.h = RB_H;
    rainbowDsc.header.stride = RB_W * 2;
    rainbowDsc.data = (const uint8_t *)rainbowPx;
    rainbowDsc.data_size = RB_W * RB_H * 2;
  }
  return &rainbowDsc;
}

static uint32_t currentColor() {
  float h = lv_slider_get_value(hueS), s = lv_slider_get_value(satS) / 100.0f;
  return hsv2rgb(h >= 360 ? 359.9f : h, s, 1);
}

static void sendColor(uint32_t rgb) {
  if (popTile >= tiles.size()) return;
  char hex[8];
  snprintf(hex, sizeof(hex), "#%06lx", (unsigned long)rgb);
  emitSet(tiles[popTile].state, hex);
}

static void colorSliderCb(lv_event_t *e) {
  uint32_t rgb = currentColor();
  lv_obj_set_style_bg_color(swatch, lv_color_hex(rgb), 0);
  lv_obj_set_style_bg_grad_color(satS, lv_color_hex(hsv2rgb(lv_slider_get_value(hueS) % 360, 1, 1)), LV_PART_MAIN);
  if (lv_event_get_code(e) == LV_EVENT_RELEASED) sendColor(rgb);
}

static void ctSliderCb(lv_event_t *e) {
  if (popTile >= tiles.size()) return;
  int k = lv_slider_get_value(ctS);
  float t = (k - 2000) / 4500.0f;
  lv_obj_set_style_bg_color(swatch, lv_color_mix(lv_color_hex(0xcfe0ff), lv_color_hex(0xffb46b), (uint8_t)(constrain(t, 0, 1) * 255)), 0);
  if (lv_event_get_code(e) != LV_EVENT_RELEASED) return;
  Tile &tl = tiles[popTile];
  int send = (tl.cfg["ctMired"] | false) ? (int)lround(1000000.0 / k) : k;
  emitSet(tl.ct, String(send));
}

static void presetCb(lv_event_t *e) {
  uint32_t rgb = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
  float h, s;
  rgb2hs(rgb, h, s);
  lv_slider_set_value(hueS, (int32_t)h, LV_ANIM_ON);
  lv_slider_set_value(satS, (int32_t)(s * 100), LV_ANIM_ON);
  lv_obj_set_style_bg_color(swatch, lv_color_hex(rgb), 0);
  sendColor(rgb);
}

void openColorPicker(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  popTile = i;
  bool hasCol = t.state.length() > 0, hasCt = t.ct.length() > 0;
  int h = 120 + (hasCol ? 170 : 0) + (hasCt ? 70 : 0);
  lv_obj_t *box = popupBox(420, h);
  lv_obj_t *title = mkLabel(box, &font_text_20, t.cfg["label"] | "Farbe");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 6);
  swatch = lv_obj_create(box);
  lv_obj_remove_style_all(swatch);
  lv_obj_set_size(swatch, 44, 44);
  lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(swatch, 2, 0);
  lv_obj_set_style_border_color(swatch, lv_color_hex(th.text), 0);
  lv_obj_set_style_border_opa(swatch, 100, 0);
  lv_obj_align(swatch, LV_ALIGN_TOP_RIGHT, 0, 0);
  int y = 64;

  String col = Values::get(t.state, "");
  uint32_t rgb = col.startsWith("#") ? strtoul(col.c_str() + 1, nullptr, 16) : 0xffffff;
  lv_obj_set_style_bg_color(swatch, lv_color_hex(rgb), 0);
  if (hasCol) {
    float hh, ss;
    rgb2hs(rgb, hh, ss);
    hueS = popupSlider(box, RB_W, 0, 359, colorSliderCb);
    lv_obj_set_style_bg_image_src(hueS, rainbow(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(hueS, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_radius(hueS, 4, LV_PART_MAIN);
    lv_slider_set_value(hueS, (int32_t)hh, LV_ANIM_OFF);
    lv_obj_align(hueS, LV_ALIGN_TOP_MID, 0, y);
    y += 50;
    satS = popupSlider(box, RB_W, 0, 100, colorSliderCb);
    lv_obj_set_style_bg_color(satS, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(satS, lv_color_hex(hsv2rgb(hh, 1, 1)), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(satS, LV_GRAD_DIR_HOR, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(satS, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_radius(satS, 4, LV_PART_MAIN);
    lv_slider_set_value(satS, (int32_t)(ss * 100), LV_ANIM_OFF);
    lv_obj_align(satS, LV_ALIGN_TOP_MID, 0, y);
    y += 44;
    // Vorlagen
    static const uint32_t PRE[] = {0xffffff, 0xffd9a0, 0xff3b30, 0xff9500, 0xffcc00, 0x34c759, 0x007aff, 0xaf52de};
    lv_obj_t *row = lv_obj_create(box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, RB_W, 40);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    for (uint32_t p : PRE) {
      lv_obj_t *b = lv_button_create(row);
      lv_obj_remove_style_all(b);
      lv_obj_set_size(b, 36, 36);
      lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(b, lv_color_hex(p), 0);
      lv_obj_set_style_border_width(b, 1, 0);
      lv_obj_set_style_border_color(b, lv_color_hex(0x808080), 0);
      lv_obj_add_event_cb(b, presetCb, LV_EVENT_CLICKED, (void *)(uintptr_t)p);
    }
    y += 56;
  }
  if (hasCt) {
    lv_obj_t *l = mkLabel(box, &font_text_16, "Farbtemperatur");
    lv_obj_set_style_text_opa(l, 170, 0);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 12, y - 8);
    int mn = t.cfg["ctMin"] | 2000, mx = t.cfg["ctMax"] | 6500;
    ctS = popupSlider(box, RB_W, mn, mx, ctSliderCb);
    lv_obj_set_style_bg_color(ctS, lv_color_hex(0xffb46b), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(ctS, lv_color_hex(0xcfe0ff), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(ctS, LV_GRAD_DIR_HOR, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ctS, LV_OPA_TRANSP, LV_PART_INDICATOR);
    double k;
    if (Values::toNumber(Values::get(t.ct, ""), k)) {
      if ((t.cfg["ctMired"] | false) && k > 0) k = 1000000.0 / k;
      lv_slider_set_value(ctS, (int32_t)k, LV_ANIM_OFF);
    }
    lv_obj_align(ctS, LV_ALIGN_TOP_MID, 0, y + 18);
  }
  lv_obj_t *done = popupBtn(box, "Fertig", true, popupCloseCb);
  lv_obj_set_width(done, 160);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// ---------------- Farbkreis-Fenster ----------------
// für kleine Farbkreis-Kacheln (oder mit "popup"): großer Kreis, Helligkeit, Vorlagen, Ein/Aus
static lv_obj_t *wpWheel, *wpMark, *wpBri, *wpBriLbl, *wpSw, *wpSwatch;
static size_t wpTile = (size_t)-1;

static void wpShowColor(float h, float s) {
  wheelPlace(wpWheel, wpMark, h, s);
  lv_obj_set_style_bg_color(wpSwatch, lv_color_hex(hsv2rgb(h >= 360 ? 0 : h, s, 1)), 0);
}

static void wpWheelCb(lv_event_t *e) {
  if (wpTile >= tiles.size()) return;
  lv_event_code_t code = lv_event_get_code(e);
  float h, s;
  wheelHit(wpWheel, h, s);
  wpShowColor(h, s);
  bool end = code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST;
  wheelSend(tiles[wpTile].state, h, s, end);
  if (end) feedback();
}

static void wpBriText(int v) {
  if (wpTile >= tiles.size()) return;
  JsonObject c = tiles[wpTile].cfg;
  double mn = c["min"] | 0.0, mx = c["max"] | 100.0;
  int pct = mx > mn ? (int)lround((v - mn) * 100.0 / (mx - mn)) : 0;
  lv_label_set_text_fmt(wpBriLbl, "%d %%", constrain(pct, 0, 100));
}

static void wpBriCb(lv_event_t *e) {
  if (wpTile >= tiles.size()) return;
  int v = lv_slider_get_value(wpBri);
  wpBriText(v);
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    feedback();
    emitSet(tiles[wpTile].target, String(v));
  }
}

static void wpPowerCb(lv_event_t *) {
  if (wpTile >= tiles.size()) return;
  bool on = lv_obj_has_state(wpSw, LV_STATE_CHECKED);
  wheelPower(tiles[wpTile], on);
  lv_obj_set_style_opa(wpWheel, on ? LV_OPA_COVER : 110, 0);
}

static void wpPresetCb(lv_event_t *e) {
  if (wpTile >= tiles.size()) return;
  uint32_t rgb = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
  float h, s;
  rgb2hs(rgb, h, s);
  wpShowColor(h, s);
  feedback();
  wheelSend(tiles[wpTile].state, h, s, true);
}

void openWheelPicker(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  wpTile = i;
  bool hasBri = t.target.length() > 0, hasPwr = t.power.length() > 0;
  lv_obj_t *box = popupBox(440, 450);
  wpBox = box;
  lv_obj_t *title = mkLabel(box, &font_text_20, t.cfg["label"] | "Farbe");
  lv_obj_set_width(title, hasPwr ? 220 : 330);
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 8);
  wpSwatch = lv_obj_create(box);
  lv_obj_remove_style_all(wpSwatch);
  lv_obj_set_size(wpSwatch, 36, 36);
  lv_obj_set_style_radius(wpSwatch, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(wpSwatch, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(wpSwatch, 2, 0);
  lv_obj_set_style_border_color(wpSwatch, lv_color_hex(th.text), 0);
  lv_obj_set_style_border_opa(wpSwatch, 100, 0);
  lv_obj_align(wpSwatch, LV_ALIGN_TOP_RIGHT, hasPwr ? -96 : 0, 2);
  if (hasPwr) {
    wpSw = lv_switch_create(box);
    lv_obj_set_size(wpSw, 80, 40);
    lv_obj_set_style_bg_color(wpSw, lv_color_hex(th.btn), LV_PART_MAIN);
    lv_obj_set_style_bg_color(wpSw, lv_color_hex(th.accent), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_align(wpSw, LV_ALIGN_TOP_RIGHT, 0, 0);
    if (wheelIsOn(t)) lv_obj_add_state(wpSw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(wpSw, wpPowerCb, LV_EVENT_VALUE_CHANGED, nullptr);
  }
  // großer Kreis
  const int D = 240, Y = 52;
  wpWheel = lv_image_create(box);
  const lv_image_dsc_t *img = wheelImage(D);
  if (img) lv_image_set_src(wpWheel, img);
  lv_obj_set_size(wpWheel, D, D);
  int wx = hasBri ? (404 - 60 - D) / 2 : (404 - D) / 2;
  lv_obj_set_pos(wpWheel, wx, Y);
  lv_obj_add_flag(wpWheel, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(wpWheel, LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_set_ext_click_area(wpWheel, 10);
  for (lv_event_code_t ev : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
    lv_obj_add_event_cb(wpWheel, wpWheelCb, ev, nullptr);
  wpMark = wheelMarker(box, 26);
  if (hasPwr && !wheelIsOn(t)) lv_obj_set_style_opa(wpWheel, 110, 0);
  String col = Values::get(t.state, "");
  const char *hx = col.c_str();
  if (*hx == '#') hx++;
  float h = 0, s = 0;
  if (strlen(hx) >= 6) rgb2hs(strtoul(hx, nullptr, 16), h, s);
  wpShowColor(h, s);
  // Helligkeit senkrecht rechts
  if (hasBri) {
    wpBri = lv_slider_create(box);
    lv_slider_set_range(wpBri, t.cfg["min"] | 0, t.cfg["max"] | 100);
    lv_obj_set_size(wpBri, 28, D - 30);
    lv_obj_set_pos(wpBri, 404 - 46, Y + 26);
    lv_obj_set_ext_click_area(wpBri, 14);
    lv_obj_set_style_bg_color(wpBri, lv_color_hex(th.btn), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(wpBri, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(wpBri, lv_color_hex(0xffffff), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(wpBri, lv_color_hex(0x404040), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(wpBri, LV_GRAD_DIR_VER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(wpBri, lv_color_hex(0xffffff), LV_PART_KNOB);
    lv_obj_set_style_pad_all(wpBri, 6, LV_PART_KNOB);
    for (lv_event_code_t ev : {LV_EVENT_VALUE_CHANGED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
      lv_obj_add_event_cb(wpBri, wpBriCb, ev, nullptr);
    wpBriLbl = mkLabel(box, &font_text_16, "");
    lv_obj_set_style_text_opa(wpBriLbl, 170, 0);
    lv_obj_set_width(wpBriLbl, 60);
    lv_obj_set_style_text_align(wpBriLbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(wpBriLbl, 404 - 62, Y);
    double b;
    if (Values::toNumber(Values::get(t.target, ""), b)) {
      lv_slider_set_value(wpBri, (int32_t)lround(b), LV_ANIM_OFF);
      wpBriText((int)lround(b));
    } else {
      lv_label_set_text(wpBriLbl, "–");
    }
  }
  // Vorlagen
  static const uint32_t PRE[] = {0xffd9a0, 0xffffff, 0xff3b30, 0xff9500, 0xffcc00, 0x34c759, 0x007aff, 0xaf52de};
  lv_obj_t *row = lv_obj_create(box);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, 404, 40);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_pos(row, 0, Y + D + 14);
  for (uint32_t p : PRE) {
    lv_obj_t *b = lv_button_create(row);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 38, 38);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(p), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x808080), 0);
    lv_obj_add_event_cb(b, wpPresetCb, LV_EVENT_CLICKED, (void *)(uintptr_t)p);
  }
  lv_obj_t *done = popupBtn(box, "Fertig", true, popupCloseCb);
  lv_obj_set_width(done, 160);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// ---------------- Rollladen-Position ----------------
static void posCb(lv_event_t *e) {
  if (popTile >= tiles.size()) return;
  int open = lv_slider_get_value(posS);
  lv_label_set_text_fmt(posLbl, "%d %% offen", open);
  if (lv_event_get_code(e) != LV_EVENT_RELEASED) return;
  Tile &t = tiles[popTile];
  emitSet(t.target, String((t.cfg["invert"] | false) ? 100 - open : open));
}

void openPositionPicker(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  popTile = i;
  lv_obj_t *box = popupBox(420, 230);
  lv_obj_t *title = mkLabel(box, &font_text_20, t.cfg["label"] | "Rollladen");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 4);
  posLbl = mkLabel(box, &font_text_28, "");
  lv_obj_align(posLbl, LV_ALIGN_TOP_RIGHT, 0, 0);
  posS = popupSlider(box, 380, 0, 100, posCb);
  double v;
  int open = 50;
  if (Values::toNumber(Values::get(t.state, ""), v)) open = constrain((int)lround(v), 0, 100);
  if (t.cfg["invert"] | false) open = 100 - open;
  lv_slider_set_value(posS, open, LV_ANIM_OFF);
  lv_label_set_text_fmt(posLbl, "%d %% offen", open);
  lv_obj_align(posS, LV_ALIGN_TOP_MID, 0, 74);
  lv_obj_t *done = popupBtn(box, "Fertig", true, popupCloseCb);
  lv_obj_set_width(done, 160);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// ---------------- Thermostat ----------------
static lv_obj_t *thIst, *thSoll, *thSw = nullptr, *thModes = nullptr;
static size_t thTile = (size_t)-1;

static void thStepCb(lv_event_t *e) {
  thermoStep(thTile, (int)(intptr_t)lv_event_get_user_data(e));
}

static void thPowerCb(lv_event_t *e) {
  if (thTile >= tiles.size()) return;
  Tile &t = tiles[thTile];
  bool on = lv_obj_has_state(thSw, LV_STATE_CHECKED);
  feedback();
  emitSet(t.power, on ? String(t.cfg["powerOn"] | "true") : String(t.cfg["powerOff"] | "false"));
}

static void thModeCb(lv_event_t *e) {
  if (thTile >= tiles.size()) return;
  Tile &t = tiles[thTile];
  size_t k = (size_t)lv_event_get_user_data(e);
  auto modes = thermoModes(t.cfg);
  if (k >= modes.size()) return;
  feedback();
  emitSet(t.mode, modes[k].first);
}

void thermoPopupRefresh(size_t i) {
  if (!overlay || !thBox || i != thTile || i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  int dec = c["decimals"] | 1;
  const char *unit = c["unit"] | "°C";
  String ist = Values::get(t.state, ""), soll = Values::get(t.target, "");
  String it = "Ist " + (ist.length() ? formatTileValue(ist.c_str(), dec, unit, nullptr) : String("–"));
  lv_label_set_text(thIst, it.c_str());
  lv_label_set_text(thSoll, soll.length() ? formatTileValue(soll.c_str(), dec, unit, nullptr).c_str() : "–");
  bool off = thermoIsOff(t);
  lv_obj_set_style_text_opa(thSoll, off ? 120 : 255, 0);
  if (thSw) {
    String p = Values::get(t.power, "");
    const char *onV = c["powerOn"];
    bool on = (onV && *onV) ? p == onV : Values::isTrue(p);
    if (on) lv_obj_add_state(thSw, LV_STATE_CHECKED); else lv_obj_remove_state(thSw, LV_STATE_CHECKED);
  }
  if (thModes) {
    String cur = Values::get(t.mode, "");
    auto modes = thermoModes(c);
    uint32_t n = lv_obj_get_child_count(thModes);
    for (uint32_t k = 0; k < n && k < modes.size(); k++) {
      lv_obj_t *b = lv_obj_get_child(thModes, k);
      bool sel = modes[k].first.equalsIgnoreCase(cur);
      lv_obj_set_style_bg_color(b, lv_color_hex(sel ? th.accent : th.btn), 0);
      lv_obj_set_style_text_color(b, lv_color_hex(sel ? th.onText : th.text), 0);
    }
  }
}

void openThermoPicker(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  JsonObject c = t.cfg;
  auto modes = thermoModes(c);
  bool hasMode = t.mode.length() > 0, hasPower = t.power.length() > 0, hasSoll = t.target.length() > 0;
  int rows = (modes.size() + 3) / 4;
  int h = 70 + (hasSoll ? 96 : 0) + (hasPower ? 62 : 0) + (hasMode ? rows * 62 + 8 : 0) + 70;
  lv_obj_t *box = popupBox(440, h);   // schließt ein offenes Fenster und setzt thBox zurück
  thTile = i;
  thBox = box;
  thSw = thModes = nullptr;
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(box, 12, 0);

  lv_obj_t *head = lv_obj_create(box);
  lv_obj_remove_style_all(head);
  lv_obj_set_size(head, LV_PCT(100), 34);
  lv_obj_t *title = mkLabel(head, &font_text_20, c["label"] | "Thermostat");
  lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);
  thIst = mkLabel(head, &font_text_20, "");
  lv_obj_set_style_text_opa(thIst, 170, 0);
  lv_obj_align(thIst, LV_ALIGN_RIGHT_MID, 0, 0);

  thSoll = nullptr;
  if (hasSoll) {
    lv_obj_t *row = lv_obj_create(box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 84);
    for (int dir : {-1, 1}) {
      lv_obj_t *b = popupBtn(row, "", false, thStepCb);
      lv_obj_remove_event_cb(b, thStepCb);
      lv_obj_add_event_cb(b, thStepCb, LV_EVENT_CLICKED, (void *)(intptr_t)dir);
      lv_obj_set_size(b, 96, 76);
      lv_label_set_text(lv_obj_get_child(b, 0), iconGlyph(dir < 0 ? "minus" : "plus"));
      lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &font_icon_40, 0);
      lv_obj_align(b, dir < 0 ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, 0, 0);
    }
    thSoll = mkLabel(row, &font_num_48, "–");
    lv_obj_set_style_text_color(thSoll, lv_color_hex(th.accent), 0);
    lv_obj_align(thSoll, LV_ALIGN_CENTER, 0, 0);
  } else {
    thSoll = mkLabel(head, &font_text_20, "");   // unsichtbar, vereinfacht die Aktualisierung
    lv_obj_add_flag(thSoll, LV_OBJ_FLAG_HIDDEN);
  }

  if (hasPower) {
    lv_obj_t *row = lv_obj_create(box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 50);
    lv_obj_t *l = mkLabel(row, &font_text_20, "Ein / Aus");
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    thSw = lv_switch_create(row);
    lv_obj_set_size(thSw, 86, 44);
    lv_obj_set_style_bg_color(thSw, lv_color_hex(th.btn), LV_PART_MAIN);
    lv_obj_set_style_bg_color(thSw, lv_color_hex(th.accent), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_align(thSw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(thSw, thPowerCb, LV_EVENT_VALUE_CHANGED, nullptr);
  }

  if (hasMode) {
    thModes = lv_obj_create(box);
    lv_obj_remove_style_all(thModes);
    lv_obj_set_size(thModes, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(thModes, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(thModes, 8, 0);
    lv_obj_set_style_pad_row(thModes, 8, 0);
    for (size_t k = 0; k < modes.size(); k++) {
      lv_obj_t *b = popupBtn(thModes, modes[k].second.c_str(), false, thModeCb);
      lv_obj_remove_event_cb(b, thModeCb);
      lv_obj_add_event_cb(b, thModeCb, LV_EVENT_CLICKED, (void *)k);
      lv_obj_set_size(b, (404 - 3 * 8) / 4, 54);
    }
  }

  lv_obj_t *foot = lv_obj_create(box);
  lv_obj_remove_style_all(foot);
  lv_obj_set_size(foot, LV_PCT(100), 52);
  lv_obj_t *done = popupBtn(foot, "Fertig", true, popupCloseCb);
  lv_obj_set_size(done, 160, 52);
  lv_obj_align(done, LV_ALIGN_RIGHT_MID, 0, 0);
  thermoPopupRefresh(i);
}

// ---------------- Diagramm ----------------
static lv_obj_t *cpChart, *cpVal, *cpFrom, *cpTo, *cpPoint, *cpStats, *cpRange[6];
static lv_obj_t *cpAxis[4];             // Skalen: links oben/unten, rechts oben/unten
static lv_obj_t *cpRow[CHART_LINES];    // je Linie: Statistik bzw. Wert am angetippten Punkt
static size_t cpTile = (size_t)-1;
static float cpHours = 24;
static std::vector<std::vector<float>> cpVals;
static int cpPts = 0;
static const float CP_RANGES[6] = {1, 6, 24, 168, 720, 8760};
static const char *CP_LABELS[6] = {"1 h", "6 h", "24 h", "7 T", "30 T", "1 J"};
static int cpRanges = 5;                // "1 J" nur, wenn der ioBroker-Adapter die Verläufe liefert
static const int CP_N = 120;

static String fmtTime(time_t t, bool withDate) {
  struct tm tm;
  localtime_r(&t, &tm);
  char b[24];
  if (withDate && cpHours > 721) strftime(b, sizeof(b), "%d.%m.%Y", &tm);
  else if (withDate) strftime(b, sizeof(b), "%d.%m. %H:%M", &tm);
  else strftime(b, sizeof(b), "%H:%M", &tm);
  return b;
}

static String fmtNum(float f, int dec, const char *unit) {
  return formatTileValue(String(f, dec).c_str(), dec, unit, nullptr);
}

// Min/Max/Ø über den gezeigten Zeitraum; leer, wenn keine Werte
static String statsText(const std::vector<float> &v, int dec, const char *unit) {
  float mn = NAN, mx = NAN;
  double sum = 0;
  int n = 0;
  for (float f : v) {
    if (isnan(f)) continue;
    mn = isnan(mn) ? f : min(mn, f);
    mx = isnan(mx) ? f : max(mx, f);
    sum += f;
    n++;
  }
  if (!n) return "";
  return "Min " + fmtNum(mn, dec, unit) + "   Max " + fmtNum(mx, dec, unit) + "   Ø " + fmtNum(sum / n, dec, unit);
}

static void cpDraw() {
  if (!cpBox || cpTile >= tiles.size()) return;
  Tile &t = tiles[cpTile];
  JsonObject c = t.cfg;
  int dec = c["decimals"] | 1;
  bool multi = t.lines.size() > 1;
  float rng[2][2];
  bool right = false;
  cpPts = chartDraw(t, cpChart, cpHours, CP_N, cpVals, rng, &right);
  if (!multi) {
    const char *unit = c["unit"] | "";
    String raw = Values::get(t.state, "");
    lv_label_set_text(cpVal, raw.length() ? formatTileValue(raw.c_str(), dec, unit, nullptr).c_str() : "–");
    String st = statsText(cpVals[0], dec, unit);
    lv_label_set_text(cpStats, st.length() ? st.c_str() : "noch keine Werte in diesem Zeitraum");
  } else {
    for (size_t i = 0; i < t.lines.size(); i++) {
      String st = statsText(cpVals[i], dec, t.lines[i].unit.c_str());
      String txt = chartLineName(t, i) + "   " + (st.length() ? st : String("noch keine Werte"));
      lv_label_set_text(cpRow[i], txt.c_str());
    }
  }
  // Skalen: Ober- und Untergrenze, rechts nur wenn belegt (in der Farbe der ersten rechten Linie)
  const char *uL = "", *uR = "";
  uint32_t colR = th.text;
  for (auto &l : t.lines) {
    if (!l.right && !*uL) uL = l.unit.c_str();
    if (l.right && !*uR) { uR = l.unit.c_str(); colR = l.color; }
  }
  lv_label_set_text(cpAxis[0], fmtNum(rng[0][1], dec, uL).c_str());
  lv_label_set_text(cpAxis[1], fmtNum(rng[0][0], dec, uL).c_str());
  for (int k = 2; k < 4; k++) {
    if (right) lv_obj_remove_flag(cpAxis[k], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(cpAxis[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_color(cpAxis[k], lv_color_hex(colR), 0);
  }
  lv_label_set_text(cpAxis[2], fmtNum(rng[1][1], dec, uR).c_str());
  lv_label_set_text(cpAxis[3], fmtNum(rng[1][0], dec, uR).c_str());
  time_t now = time(nullptr);
  bool clock = now > 1700000000;
  lv_label_set_text(cpFrom, clock ? fmtTime(now - (time_t)(cpHours * 3600), cpHours >= 24).c_str()
                                  : ("vor " + chartRangeText(cpHours)).c_str());
  lv_label_set_text(cpTo, "jetzt");
  lv_label_set_text(cpPoint, multi ? "Punkt antippen für die Werte zu dieser Zeit" : "Punkt antippen für Wert und Uhrzeit");
  float maxH = chartMaxHours(t);
  for (int i = 0; i < cpRanges; i++) {
    bool sel = fabsf(CP_RANGES[i] - cpHours) < 0.01f, ok = CP_RANGES[i] <= maxH + 0.01f;
    lv_obj_set_style_bg_color(cpRange[i], lv_color_hex(sel ? th.accent : th.btn), 0);
    lv_obj_set_style_text_color(cpRange[i], lv_color_hex(sel ? th.onText : th.text), 0);
    lv_obj_set_style_opa(cpRange[i], ok ? LV_OPA_COVER : 90, 0);
    if (ok) lv_obj_add_flag(cpRange[i], LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(cpRange[i], LV_OBJ_FLAG_CLICKABLE);
  }
}

static void cpRangeCb(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  feedback();
  cpHours = CP_RANGES[i];
  cpDraw();
}

static void cpPointCb(lv_event_t *) {
  if (cpTile >= tiles.size() || cpPts <= 0) return;
  uint32_t id = lv_chart_get_pressed_point(cpChart);
  if (id == LV_CHART_POINT_NONE || (int)id >= cpPts) return;
  Tile &t = tiles[cpTile];
  int dec = t.cfg["decimals"] | 1;
  // Abschnitte gleich lang, der letzte endet jetzt
  float secPer = cpHours * 3600 / cpPts;
  time_t when = time(nullptr) - (time_t)((cpPts - 1 - (int)id) * secPer + secPer / 2);
  String tm = time(nullptr) > 1700000000 ? fmtTime(when, cpHours >= 24) : String("");
  auto at = [&](size_t li) -> float {
    const std::vector<float> &v = cpVals[li];
    int k = (int)id - (cpPts - (int)v.size());
    return k < 0 || k >= (int)v.size() ? NAN : v[k];
  };
  if (t.lines.size() <= 1) {
    float f = at(0);
    if (isnan(f)) {
      lv_label_set_text(cpPoint, "kein Wert");
      return;
    }
    String txt = (tm.length() ? tm + "  ·  " : String("")) + fmtNum(f, dec, t.cfg["unit"] | "");
    lv_label_set_text(cpPoint, txt.c_str());
    return;
  }
  lv_label_set_text(cpPoint, tm.length() ? tm.c_str() : "angetippter Punkt");
  for (size_t i = 0; i < t.lines.size(); i++) {
    float f = at(i);
    String txt = chartLineName(t, i) + "   " + (isnan(f) ? String("kein Wert") : fmtNum(f, dec, t.lines[i].unit.c_str()));
    lv_label_set_text(cpRow[i], txt.c_str());
  }
}

void openChartPicker(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  lv_obj_t *box = popupBox(460, 430);
  cpBox = box;
  cpTile = i;
  cpHours = chartHours(t);
  if (cpHours < 1) cpHours = 1;
  size_t nl = t.lines.size();
  bool multi = nl > 1;
  // mit mehreren Linien wird das Diagramm flacher, darunter steht je Linie eine Zeile
  int H = multi ? min(200, 240 - 21 * (int)nl) : 200;
  lv_obj_t *title = mkLabel(box, &font_text_20, t.cfg["label"] | "Verlauf");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 0);
  cpVal = mkLabel(box, &font_text_28, "–");
  lv_obj_set_style_text_color(cpVal, lv_color_hex(th.accent), 0);
  lv_obj_align(cpVal, LV_ALIGN_TOP_RIGHT, 0, -4);
  if (multi) lv_obj_add_flag(cpVal, LV_OBJ_FLAG_HIDDEN);

  cpChart = lv_chart_create(box);
  lv_obj_set_size(cpChart, 424, H);
  lv_obj_set_pos(cpChart, 0, 40);
  lv_chart_set_type(cpChart, LV_CHART_TYPE_LINE);
  lv_chart_set_div_line_count(cpChart, 4, 5);
  lv_obj_set_style_bg_opa(cpChart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(cpChart, 0, 0);
  lv_obj_set_style_pad_all(cpChart, 0, 0);
  lv_obj_set_style_line_color(cpChart, lv_color_hex(th.text), LV_PART_MAIN);
  lv_obj_set_style_line_opa(cpChart, 30, LV_PART_MAIN);
  lv_obj_set_style_line_width(cpChart, multi ? 2 : 3, LV_PART_ITEMS);
  lv_obj_set_style_width(cpChart, 0, LV_PART_INDICATOR);
  lv_obj_set_style_height(cpChart, 0, LV_PART_INDICATOR);
  lv_obj_set_style_width(cpChart, 10, LV_PART_INDICATOR | LV_STATE_PRESSED);
  lv_obj_set_style_height(cpChart, 10, LV_PART_INDICATOR | LV_STATE_PRESSED);
  for (auto &l : t.lines)
    lv_chart_add_series(cpChart, lv_color_hex(nl == 1 ? th.accent : l.color),
                        l.right ? LV_CHART_AXIS_SECONDARY_Y : LV_CHART_AXIS_PRIMARY_Y);
  lv_obj_add_event_cb(cpChart, cpPointCb, LV_EVENT_VALUE_CHANGED, nullptr);
  // Skalenwerte in den Ecken des Diagramms
  for (int k = 0; k < 4; k++) {
    cpAxis[k] = mkLabel(box, &font_text_16, "");
    lv_obj_set_style_text_opa(cpAxis[k], 150, 0);
    lv_obj_remove_flag(cpAxis[k], LV_OBJ_FLAG_CLICKABLE);
  }
  lv_obj_set_pos(cpAxis[0], 2, 42);
  lv_obj_set_pos(cpAxis[1], 2, 40 + H - 20);
  lv_obj_align(cpAxis[2], LV_ALIGN_TOP_RIGHT, -2, 42);
  lv_obj_align(cpAxis[3], LV_ALIGN_TOP_RIGHT, -2, 40 + H - 20);

  int y = 40 + H + 6;
  cpFrom = mkLabel(box, &font_text_16, "");
  lv_obj_set_style_text_opa(cpFrom, 150, 0);
  lv_obj_set_pos(cpFrom, 0, y);
  cpTo = mkLabel(box, &font_text_16, "jetzt");
  lv_obj_set_style_text_opa(cpTo, 150, 0);
  lv_obj_align(cpTo, LV_ALIGN_TOP_RIGHT, 0, y);
  cpPoint = mkLabel(box, multi ? &font_text_16 : &font_text_20, "");
  lv_obj_set_pos(cpPoint, 0, y + 26);
  cpStats = mkLabel(box, &font_text_16, "");
  lv_obj_set_style_text_opa(cpStats, 190, 0);
  lv_obj_set_pos(cpStats, 0, y + 56);
  for (size_t k = 0; k < CHART_LINES; k++) cpRow[k] = nullptr;
  if (multi) {
    lv_obj_add_flag(cpStats, LV_OBJ_FLAG_HIDDEN);
    for (size_t k = 0; k < nl; k++) {
      chartLegendItem(box, t.lines[k].color, &cpRow[k], 424);
      lv_obj_set_pos(lv_obj_get_parent(cpRow[k]), 0, y + 50 + (int)k * 21);
    }
  }

  cpRanges = Store::history() ? 6 : 5;
  int rw = cpRanges == 6 ? 52 : 62, rs = cpRanges == 6 ? 56 : 68;
  for (int k = 0; k < cpRanges; k++) {
    cpRange[k] = popupBtn(box, CP_LABELS[k], false, cpRangeCb);
    lv_obj_remove_event_cb(cpRange[k], cpRangeCb);
    lv_obj_add_event_cb(cpRange[k], cpRangeCb, LV_EVENT_CLICKED, (void *)(intptr_t)k);
    lv_obj_set_size(cpRange[k], rw, 50);
    lv_obj_align(cpRange[k], LV_ALIGN_BOTTOM_LEFT, k * rs, 0);
  }
  lv_obj_t *done = popupBtn(box, "Fertig", true, popupCloseCb);
  lv_obj_set_size(done, 80, 50);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  cpDraw();
}

void chartPopupRefresh(const String &state) {
  if (!overlay || !cpBox || cpTile >= tiles.size() || !chartHasState(tiles[cpTile], state)) return;
  cpDraw();
}

bool chartPopupZoom(int dir) {
  if (!overlay || !cpBox || cpTile >= tiles.size()) return false;
  float next = chartZoomStep(tiles[cpTile], cpHours, dir);
  if (next != cpHours) {
    cpHours = next;
    feedback();
    cpDraw();
  }
  return true;
}

}  // namespace Gui
