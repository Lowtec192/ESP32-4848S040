// Fenster über der Oberfläche: Bestätigung, Farbwahl, Rollladen-Position
#include "Gui.h"
#include "GuiInternal.h"
#include "config.h"
#include "Values.h"

namespace Gui {

static lv_obj_t *overlay = nullptr;
static std::function<void()> pendingYes;
static size_t popTile = 0;
static lv_obj_t *swatch, *hueS, *satS, *ctS, *posS, *posLbl;

bool popupOpen() { return overlay != nullptr; }

static lv_obj_t *thBox = nullptr;   // Thermostat-Fenster (unten)
void closePopup() {
  if (overlay) lv_obj_delete(overlay);
  overlay = nullptr;
  thBox = nullptr;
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

static uint32_t hsv2rgb(float h, float s, float v) {
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c, r, g, b;
  if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; }
  else if (h < 180) { r = 0; g = c; b = x; } else if (h < 240) { r = 0; g = x; b = c; }
  else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
  return ((uint32_t)lroundf((r + m) * 255) << 16) | ((uint32_t)lroundf((g + m) * 255) << 8) | (uint32_t)lroundf((b + m) * 255);
}

static void rgb2hs(uint32_t rgb, float &h, float &s) {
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

}  // namespace Gui
