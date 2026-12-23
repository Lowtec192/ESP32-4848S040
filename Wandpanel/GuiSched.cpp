// Zeitpläne: je Kachel (layout: tile.sched) und die Kachel „Zeitschaltuhr“.
// Ausgeführt werden die Pläne vom ioBroker-Adapter – er schaltet auch, wenn das Panel aus ist, und jeder
// Schaltbefehl des Panels geht ohnehin über ihn. Das Panel bearbeitet und zeigt nur an; die nächsten
// Schaltzeiten meldet der Adapter ({"t":"sched",...}).
//
// tile.sched = {"sid":"a1b2c3","on":true,"edit":true,"rules":[
//   {"d":31,"k":"t","t":"06:30","a":"on"},            d: Wochentage (Bit 0 = Mo … Bit 6 = So)
//   {"d":127,"k":"ss","o":-15,"a":"off"}]}             k: t = Uhrzeit, sr/ss = Sonnenauf-/-untergang, o: Versatz in min
// a: "on", "off", "trig", "up", "down", Zahl oder "#rrggbb" (je nach Kacheltyp)
#include "GuiInternal.h"
#include "Gui.h"
#include "Layout.h"
#include "Link.h"
#include "Backup.h"
#include "Snap.h"
#include "Values.h"
#include "config.h"
#include <map>
#include <algorithm>
#include <time.h>

#include "Sd.h"

namespace Gui {

static const int RULES_MAX = 8;
static const char *DAY[] = {"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
static const uint32_t WHEEL_COLS[] = {0xff0000, 0xff8000, 0xffd000, 0x00c000, 0x00c0ff, 0x0040ff, 0xa000ff, 0xffffff};

// ---------------- Meldungen des Adapters ----------------
struct NextInfo { uint32_t ts = 0; String a; int r = -1; };
static std::map<String, NextInfo> nextOf;   // sid -> nächste Schaltung
static String adapterNote;                  // z. B. "Standort fehlt …"
static uint32_t infoAt = 0;                 // millis() der letzten Meldung, 0 = noch keine
static std::vector<String> lockedSids;      // im Adapter gesperrt (Notfallebene im Adapter, wirkt auch ohne Panel)

static bool isLocked(const String &sid) { return std::find(lockedSids.begin(), lockedSids.end(), sid) != lockedSids.end(); }

static void timersRefresh();
static void badgesRefresh();

void schedMessage(JsonDocument &d) {   // {"t":"sched","n":{"sid":{"ts":..,"a":"on","r":0}},"note":".."}
  nextOf.clear();
  for (JsonPair kv : d["n"].as<JsonObject>()) {
    NextInfo n;
    n.ts = kv.value()["ts"] | 0;
    n.r = kv.value()["r"] | -1;
    JsonVariant a = kv.value()["a"];
    n.a = a.is<const char *>() ? String(a.as<const char *>()) : a.as<String>();
    nextOf[kv.key().c_str()] = n;
  }
  adapterNote = d["note"] | "";
  lockedSids.clear();
  for (JsonVariant v : d["off"].as<JsonArray>()) lockedSids.push_back(v.as<String>());
  infoAt = millis() | 1;
  timersRefresh();
}

// ---------------- Kacheln und Aktionen ----------------
bool schedCapable(TileType t) {
  return t == T_SWITCH || t == T_BUTTON || t == T_SCENE || t == T_SLIDER || t == T_SHUTTER || t == T_THERMO || t == T_WHEEL;
}

static JsonObject schedOf(JsonObject c) { return c["sched"].as<JsonObject>(); }

static bool schedActive(JsonObject c) {
  JsonObject s = schedOf(c);
  return !s.isNull() && (s["on"] | true) && s["rules"].as<JsonArray>().size() > 0;
}

// Zahlenbereich für Regler, Thermostat und Rollladen
struct NumRange { double mn, mx, step; String unit; bool has; };
static NumRange numRange(Tile &t) {
  JsonObject c = t.cfg;
  switch (t.type) {
    case T_SLIDER: return {c["min"] | 0.0, c["max"] | 100.0, max(0.01, (double)(c["step"] | 1.0)), String(c["unit"] | ""), true};
    case T_THERMO: return {c["min"] | 5.0, c["max"] | 30.0, max(0.1, (double)(c["step"] | 0.5)), String(c["unit"] | "°C"), t.target.length() > 0};
    case T_SHUTTER: return {0, 100, 5, "% offen", t.target.length() > 0};
    default: return {0, 0, 1, "", false};
  }
}

struct ActOpt { String a, label; };
static std::vector<ActOpt> fixedActs(Tile &t) {
  std::vector<ActOpt> v;
  JsonObject c = t.cfg;
  switch (t.type) {
    case T_SWITCH: v = {{"on", "an"}, {"off", "aus"}}; break;
    case T_BUTTON:
    case T_SCENE: v = {{"trig", "auslösen"}}; break;
    case T_SHUTTER:
      if ((c["up"].is<const char *>() && strlen(c["up"])) || t.target.length()) v.push_back({"up", "auf"});
      if ((c["down"].is<const char *>() && strlen(c["down"])) || t.target.length()) v.push_back({"down", "ab"});
      break;
    case T_THERMO:
    case T_WHEEL:
      if (t.power.length()) v = {{"on", "an"}, {"off", "aus"}};
      break;
    default: break;
  }
  return v;
}

static String fmtNum(double d) {
  char b[24];
  if (fabs(d - round(d)) < 0.001) snprintf(b, sizeof(b), "%.0f", d);
  else snprintf(b, sizeof(b), "%.1f", d);
  String s(b);
  s.replace('.', ',');
  return s;
}

static String actText(Tile &t, const String &a) {
  for (auto &o : fixedActs(t))
    if (o.a == a) return o.label;
  if (a == "on") return "an";
  if (a == "off") return "aus";
  if (a == "trig") return "auslösen";
  if (a.startsWith("#")) return "Farbe";
  double d = a.toDouble();
  NumRange r = numRange(t);
  return fmtNum(d) + (r.unit.length() ? " " + r.unit : "");
}

static String actOfRule(JsonObject r) {
  JsonVariant a = r["a"];
  if (a.is<const char *>()) return String(a.as<const char *>());
  char b[24];
  snprintf(b, sizeof(b), "%g", a.as<double>());
  return b;
}

static String daysText(uint8_t m) {
  m &= 127;
  if (m == 127) return "täglich";
  if (m == 31) return "Mo–Fr";
  if (m == 96) return "Sa, So";
  if (!m) return "nie";
  String s;
  for (int i = 0; i < 7;) {
    if (!(m & (1 << i))) { i++; continue; }
    int j = i;
    while (j + 1 < 7 && (m & (1 << (j + 1)))) j++;
    if (s.length()) s += ", ";
    if (j - i >= 2) s += String(DAY[i]) + "–" + DAY[j];
    else {
      s += DAY[i];
      if (j > i) s += String(", ") + DAY[j];
    }
    i = j + 1;
  }
  return s;
}

static String whenText(JsonObject r, bool shortForm = false) {
  const char *k = r["k"] | "t";
  if (!strcmp(k, "t")) return String(r["t"] | "00:00");
  int o = r["o"] | 0;
  String s = !strcmp(k, "sr") ? (shortForm ? "Aufgang" : "Sonnenaufgang") : (shortForm ? "Untergang" : "Sonnenuntergang");
  if (o) s += String(o > 0 ? " +" : " −") + String(abs(o)) + " min";
  return s;
}

// "heute 06:30", "morgen 22:00", "Mi 06:30"
static String tsText(uint32_t ts) {
  time_t now = time(nullptr), tt = ts;
  if (now < 1700000000 || !ts) return "";
  struct tm a, b;
  localtime_r(&now, &a);
  localtime_r(&tt, &b);
  char hm[8];
  strftime(hm, sizeof(hm), "%H:%M", &b);
  time_t d0 = now - (a.tm_hour * 3600 + a.tm_min * 60 + a.tm_sec);
  long days = (long)((tt - d0) / 86400);
  if (tt < d0) days = -1;
  if (days == 0) return String("heute ") + hm;
  if (days == 1) return String("morgen ") + hm;
  if (days > 1 && days < 7) return String(DAY[(b.tm_wday + 6) % 7]) + " " + hm;
  char dm[8];
  strftime(dm, sizeof(dm), "%d.%m.", &b);
  return String(dm) + " " + hm;
}

// nächste Schaltung einer Kachel als Text ("" = keine bekannt)
static String nextText(Tile &t, bool withAct = true) {
  JsonObject s = schedOf(t.cfg);
  if (s.isNull()) return "";
  if (!(s["on"] | true)) return "aus";
  if (isLocked(String(s["sid"] | ""))) return "im Adapter gesperrt";
  auto it = nextOf.find(String(s["sid"] | ""));
  if (it == nextOf.end() || !it->second.ts) return "";
  String txt = tsText(it->second.ts);
  if (withAct && txt.length()) txt += " · " + actText(t, it->second.a);
  return txt;
}

static String statusLine() {
  if (!Link::adapterConnected()) return "Adapter nicht verbunden – geschaltet wird im Adapter, auch wenn das Panel aus ist";
  if (adapterNote.length()) return adapterNote;
  if (!infoAt) return "Adapter kennt die Zeitpläne noch nicht (ab Adapter 0.7.0)";
  return "";
}

// ---------------- Speichern ----------------
static String newSid() {
  char b[8];
  snprintf(b, sizeof(b), "%06lx", (unsigned long)(esp_random() & 0xffffff));
  return b;
}

static JsonObject schedEnsure(Tile &t) {
  JsonObject s = schedOf(t.cfg);
  if (s.isNull()) s = t.cfg["sched"].to<JsonObject>();
  if (!s["sid"].is<const char *>() || !strlen(s["sid"])) s["sid"] = newSid();
  if (!s["on"].is<bool>()) s["on"] = true;
  if (!s["rules"].is<JsonArray>()) s["rules"].to<JsonArray>();
  return s;
}

static void commit(Tile &t, const char *what) {
  String err;
  if (!Layout::commit(err)) { toast("Speichern fehlgeschlagen: " + err); return; }
  Link::sendIds();   // neue Revision: der Adapter holt sich die Pläne
  Backup::scheduleAuto();
  Events::add("Zeitplan %s (Panel): %s", what, (const char *)(t.cfg["label"] | ""));
  badgesRefresh();
  timersRefresh();
}

// ---------------- Uhr-Symbol an Kacheln ----------------
// Platz rechts oben für das Symbol: was dort sitzt (Wert, Knöpfe), rückt ein Stück nach links
static const int BADGE_SHIFT = 16;
static void badgeShift(Tile &t, lv_obj_t *badge, bool on) {
  uint32_t n = lv_obj_get_child_count(t.obj);
  for (uint32_t k = 0; k < n; k++) {
    lv_obj_t *c = lv_obj_get_child(t.obj, k);
    if (c == badge || lv_obj_get_style_align(c, LV_PART_MAIN) != LV_ALIGN_TOP_RIGHT || lv_obj_get_style_y(c, LV_PART_MAIN) > 12) continue;
    lv_obj_set_style_translate_x(c, on ? -BADGE_SHIFT : 0, 0);
  }
}

void schedBadge(Tile &t) {
  if (!schedCapable(t.type) || !t.obj) return;
  bool on = schedActive(t.cfg);
  lv_obj_t *b = (lv_obj_t *)lv_obj_get_user_data(t.obj);
  if (on && !b) {
    b = mkLabel(t.obj, &font_icon_24, iconGlyph("clock-outline"));
    lv_obj_add_flag(b, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_transform_scale(b, 150, 0);   // ~14 px
    lv_obj_set_style_transform_pivot_x(b, 24, 0);
    lv_obj_set_style_transform_pivot_y(b, 0, 0);
    lv_obj_set_style_text_opa(b, 170, 0);
    lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 2, -3);    // 8 px vom Rand, nicht in der Rundung
    lv_obj_set_user_data(t.obj, b);
    badgeShift(t, b, true);
  } else if (!on && b) {
    badgeShift(t, b, false);
    lv_obj_delete(b);
    lv_obj_set_user_data(t.obj, nullptr);
  }
}

static void badgesRefresh() {
  for (auto &t : tiles)
    if (schedCapable(t.type)) {
      bool had = lv_obj_get_user_data(t.obj) != nullptr;
      schedBadge(t);
      if (had != (lv_obj_get_user_data(t.obj) != nullptr)) Snap::dirty(pageOf(t.obj));
    }
}

// ---------------- Regel bearbeiten ----------------
static size_t edTile = (size_t)-1;
static int edRule = -1;                 // -1 = neue Regel
static uint8_t edDays = 127;
static String edKind = "t", edAct;
static int edH = 7, edM = 0, edOff = 0;
static double edNum = 0;
static lv_obj_t *edDayBtn[7], *edKindBtn[3], *edRollH, *edRollM, *edRollOff, *edTimeBox, *edSunBox, *edNumLbl, *edNumS;
static std::vector<lv_obj_t *> edActBtns;
static std::vector<String> edActVals;

static void openSchedEditor(size_t i);
static void openRule(size_t i, int rule);

static void styleToggle(lv_obj_t *b, bool on) {
  lv_obj_set_style_bg_color(b, lv_color_hex(on ? th.accent : th.btn), 0);
  lv_obj_set_style_text_color(b, lv_color_hex(on ? th.onText : th.text), 0);
}

static lv_obj_t *toggleBtn(lv_obj_t *parent, const char *txt, int w, lv_event_cb_t cb, intptr_t ud) {
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, w, 46);
  lv_obj_set_style_radius(b, 10, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_opa(b, 200, LV_STATE_PRESSED);
  lv_obj_t *l = mkLabel(b, &font_text_20, txt);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
  return b;
}

static void edPaint() {
  for (int i = 0; i < 7; i++) styleToggle(edDayBtn[i], edDays & (1 << i));
  static const char *K[] = {"t", "sr", "ss"};
  for (int i = 0; i < 3; i++) styleToggle(edKindBtn[i], edKind == K[i]);
  if (edKind == "t") { lv_obj_remove_flag(edTimeBox, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(edSunBox, LV_OBJ_FLAG_HIDDEN); }
  else { lv_obj_add_flag(edTimeBox, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(edSunBox, LV_OBJ_FLAG_HIDDEN); }
  for (size_t i = 0; i < edActBtns.size(); i++) styleToggle(edActBtns[i], edAct == edActVals[i]);
  if (edNumLbl && edTile < tiles.size()) {
    bool numSel = edAct.length() && !edAct.startsWith("#") && (isdigit(edAct[0]) || edAct[0] == '-');
    NumRange r = numRange(tiles[edTile]);
    lv_label_set_text(edNumLbl, (fmtNum(edNum) + (r.unit.length() ? " " + r.unit : "")).c_str());
    lv_obj_set_style_text_opa(edNumLbl, numSel ? 255 : 120, 0);
  }
}

static void edDayCb(lv_event_t *e) { edDays ^= 1 << (int)(intptr_t)lv_event_get_user_data(e); edPaint(); }
static void edKindCb(lv_event_t *e) {
  static const char *K[] = {"t", "sr", "ss"};
  edKind = K[(int)(intptr_t)lv_event_get_user_data(e)];
  edPaint();
}
static void edActCb(lv_event_t *e) { edAct = edActVals[(size_t)(intptr_t)lv_event_get_user_data(e)]; edPaint(); }
static void edNumCb(lv_event_t *e) {
  if (edTile >= tiles.size()) return;
  NumRange r = numRange(tiles[edTile]);
  edNum = r.mn + lv_slider_get_value(edNumS) * r.step;
  edAct = String(edNum, (fabs(edNum - round(edNum)) < 0.001) ? 0 : 2);
  edPaint();
}

static void edBack(lv_event_t *) { openSchedEditor(edTile); }

static void edSave(lv_event_t *) {
  if (edTile >= tiles.size()) return;
  Tile &t = tiles[edTile];
  if (!(edDays & 127)) { toast("Mindestens einen Wochentag wählen"); return; }
  if (!edAct.length()) { toast("Bitte eine Aktion wählen"); return; }
  JsonObject s = schedEnsure(t);
  JsonArray rules = s["rules"];
  JsonObject r;
  if (edRule >= 0 && edRule < (int)rules.size()) r = rules[edRule];
  else {
    if ((int)rules.size() >= RULES_MAX) { toast("Höchstens 8 Regeln je Kachel"); return; }
    r = rules.add<JsonObject>();
  }
  r.clear();
  r["d"] = edDays & 127;
  r["k"] = edKind;
  if (edKind == "t") {
    edH = lv_roller_get_selected(edRollH);
    edM = lv_roller_get_selected(edRollM);
    char b[6];
    snprintf(b, sizeof(b), "%02d:%02d", edH, edM);
    r["t"] = b;
  } else {
    edOff = (int)lv_roller_get_selected(edRollOff) * 5 - 120;
    r["o"] = edOff;
  }
  if (edAct.startsWith("#") || !(isdigit(edAct[0]) || edAct[0] == '-')) r["a"] = edAct;
  else r["a"] = edAct.toDouble();
  commit(t, edRule >= 0 ? "geändert" : "angelegt");
  openSchedEditor(edTile);
}

static void edDelete(lv_event_t *) {
  if (edTile >= tiles.size()) return;
  Tile &t = tiles[edTile];
  JsonObject s = schedOf(t.cfg);
  if (!s.isNull() && edRule >= 0 && edRule < (int)s["rules"].as<JsonArray>().size()) {
    s["rules"].as<JsonArray>().remove(edRule);
    commit(t, "gelöscht");
  }
  openSchedEditor(edTile);
}

static void openRule(size_t i, int rule) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  edTile = i;
  edRule = rule;
  JsonObject s = schedOf(t.cfg);
  JsonObject r;
  if (!s.isNull() && rule >= 0) r = s["rules"][rule];
  NumRange nr = numRange(t);
  auto acts = fixedActs(t);
  if (!r.isNull()) {
    edDays = r["d"] | 127;
    edKind = r["k"] | "t";
    String hm = r["t"] | "07:00";
    edH = constrain(hm.substring(0, 2).toInt(), 0, 23);
    edM = constrain(hm.substring(3, 5).toInt(), 0, 59);
    edOff = constrain((int)(r["o"] | 0), -120, 120);
    JsonVariant a = r["a"];
    if (a.is<const char *>()) edAct = a.as<const char *>();
    else { edNum = a.as<double>(); edAct = String(edNum, 2); }
  } else {
    edDays = 127;
    edKind = "t";
    edH = 7;
    edM = 0;
    edOff = 0;
    edAct = acts.size() ? acts[0].a : "";
    edNum = nr.has ? (nr.mn + nr.mx) / 2 : 0;
    if (nr.has && !acts.size()) edAct = String(edNum, 2);
  }
  if (nr.has && edAct.length() && (isdigit(edAct[0]) || edAct[0] == '-')) edNum = edAct.toDouble();

  int bw = min(SCREEN_W - 16, 470), bh = SCREEN_H - 16;
  lv_obj_t *box = popupBox(bw, bh);
  int iw = bw - 36;
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(box, 10, 0);
  lv_obj_t *title = mkLabel(box, &font_text_20, (String(rule >= 0 ? "Regel bearbeiten · " : "Neue Regel · ") + (t.cfg["label"] | "")).c_str());
  lv_obj_set_width(title, iw);
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);

  // Wochentage
  lv_obj_t *row = lv_obj_create(box);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, iw, 46);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  for (int d = 0; d < 7; d++) edDayBtn[d] = toggleBtn(row, DAY[d], (iw - 6 * 6) / 7, edDayCb, d);

  // Auslöser
  row = lv_obj_create(box);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, iw, 46);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  static const char *KL[] = {"Uhrzeit", "Sonne auf", "Sonne unter"};
  for (int k = 0; k < 3; k++) edKindBtn[k] = toggleBtn(row, KL[k], (iw - 12) / 3, edKindCb, k);

  // Uhrzeit bzw. Versatz
  lv_obj_t *area = lv_obj_create(box);
  lv_obj_remove_style_all(area);
  lv_obj_set_size(area, iw, 124);
  edTimeBox = lv_obj_create(area);
  lv_obj_remove_style_all(edTimeBox);
  lv_obj_set_size(edTimeBox, iw, 124);
  auto mkRoller = [&](lv_obj_t *parent, const String &opts, int w, int sel) {
    lv_obj_t *r = lv_roller_create(parent);
    lv_roller_set_options(r, opts.c_str(), LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, w);
    lv_obj_set_style_text_font(r, &font_text_28, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(th.btn), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(th.text), 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(th.accent), LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, lv_color_hex(th.onText), LV_PART_SELECTED);
    lv_roller_set_selected(r, sel, LV_ANIM_OFF);
    return r;
  };
  String oh, om, oo;
  for (int h = 0; h < 24; h++) { char b[4]; snprintf(b, sizeof(b), "%02d", h); oh += String(h ? "\n" : "") + b; }
  for (int m = 0; m < 60; m++) { char b[4]; snprintf(b, sizeof(b), "%02d", m); om += String(m ? "\n" : "") + b; }
  for (int o = -120; o <= 120; o += 5) oo += String(o == -120 ? "" : "\n") + (o > 0 ? "+" : o < 0 ? "−" : "±") + String(abs(o)) + " min";
  edRollH = mkRoller(edTimeBox, oh, 110, edH);
  lv_obj_align(edRollH, LV_ALIGN_CENTER, -70, 0);
  lv_obj_t *colon = mkLabel(edTimeBox, &font_text_28, ":");
  lv_obj_align(colon, LV_ALIGN_CENTER, 0, 0);
  edRollM = mkRoller(edTimeBox, om, 110, edM);
  lv_obj_align(edRollM, LV_ALIGN_CENTER, 70, 0);
  edSunBox = lv_obj_create(area);
  lv_obj_remove_style_all(edSunBox);
  lv_obj_set_size(edSunBox, iw, 124);
  edRollOff = mkRoller(edSunBox, oo, 200, (edOff + 120) / 5);
  lv_obj_align(edRollOff, LV_ALIGN_CENTER, 0, 0);

  // Aktion
  edActBtns.clear();
  edActVals.clear();
  edNumLbl = edNumS = nullptr;
  row = lv_obj_create(box);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, iw, 46);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, t.type == T_WHEEL ? 6 : 8, 0);
  int fixedW = nr.has ? 80 : (t.type == T_WHEEL ? 60 : 110);
  for (auto &o : acts) {
    edActVals.push_back(o.a);
    edActBtns.push_back(toggleBtn(row, o.label.c_str(), fixedW, edActCb, edActVals.size() - 1));
  }
  if (t.type == T_WHEEL) {   // Farben als Auswahl
    for (uint32_t c : WHEEL_COLS) {
      char hx[8];
      snprintf(hx, sizeof(hx), "#%06lx", (unsigned long)c);
      edActVals.push_back(hx);
      lv_obj_t *b = toggleBtn(row, "", 28, edActCb, edActVals.size() - 1);
      lv_obj_set_style_border_width(b, 3, 0);
      lv_obj_set_style_border_color(b, lv_color_hex(c), 0);
      edActBtns.push_back(b);
    }
  }
  if (nr.has) {   // Zahl: Regler, Auswahl durch Ziehen
    int32_t steps = (int32_t)lround((nr.mx - nr.mn) / nr.step);
    int sw = iw - (int)acts.size() * (fixedW + 8) - 110;
    edNumS = popupSlider(row, max(100, sw), 0, max((int32_t)1, steps), edNumCb);
    lv_slider_set_value(edNumS, (int32_t)lround((edNum - nr.mn) / nr.step), LV_ANIM_OFF);
    edNumLbl = mkLabel(row, &font_text_20, "");
    lv_obj_set_width(edNumLbl, 100);
    lv_obj_set_style_text_align(edNumLbl, LV_TEXT_ALIGN_RIGHT, 0);
  }

  // Knöpfe
  row = lv_obj_create(box);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, iw, 52);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  if (rule >= 0) lv_obj_set_width(popupBtn(row, "Löschen", false, edDelete), (iw - 16) / 3);
  lv_obj_set_width(popupBtn(row, "Zurück", false, edBack), (iw - 16) / 3);
  lv_obj_set_width(popupBtn(row, "Übernehmen", true, edSave), (iw - 16) / 3);
  edPaint();
}

// ---------------- Zeitplan einer Kachel ----------------
static lv_obj_t *scSw = nullptr;

static void scRuleCb(lv_event_t *e) { openRule(edTile, (int)(intptr_t)lv_event_get_user_data(e)); }
static void scAddCb(lv_event_t *) {
  if (edTile >= tiles.size()) return;
  JsonObject s = schedOf(tiles[edTile].cfg);
  if (!s.isNull() && (int)s["rules"].as<JsonArray>().size() >= RULES_MAX) { toast("Höchstens 8 Regeln je Kachel"); return; }
  openRule(edTile, -1);
}
static void scSwCb(lv_event_t *) {
  if (edTile >= tiles.size()) return;
  Tile &t = tiles[edTile];
  JsonObject s = schedEnsure(t);
  s["on"] = lv_obj_has_state(scSw, LV_STATE_CHECKED);
  commit(t, (s["on"] | true) ? "eingeschaltet" : "ausgeschaltet");
}

static lv_obj_t *listRow(lv_obj_t *parent, int w, const String &left, const String &right, lv_event_cb_t cb, intptr_t ud) {
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, w, 54);
  lv_obj_set_style_radius(b, 10, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(th.btn), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_opa(b, 200, LV_STATE_PRESSED);
  lv_obj_set_style_pad_hor(b, 12, 0);
  lv_obj_t *l = mkLabel(b, &font_text_20, left.c_str());
  lv_obj_set_width(l, w - 24 - (right.length() ? 130 : 0));
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
  if (right.length()) {
    lv_obj_t *r = mkLabel(b, &font_text_16, right.c_str());
    lv_obj_set_style_text_opa(r, 170, 0);
    lv_obj_set_width(r, 126);
    lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(r, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(r, LV_ALIGN_RIGHT_MID, 0, 0);
  }
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
  return b;
}

static lv_obj_t *mkSwitch(lv_obj_t *parent, bool on) {
  lv_obj_t *sw = lv_switch_create(parent);
  lv_obj_set_size(sw, 64, 34);
  lv_obj_set_style_bg_color(sw, lv_color_hex(th.btn), LV_PART_MAIN);
  lv_obj_set_style_bg_color(sw, lv_color_hex(th.accent), LV_PART_INDICATOR | LV_STATE_CHECKED);
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  return sw;
}

static void openSchedEditor(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  edTile = i;
  JsonObject s = schedOf(t.cfg);
  int bw = min(SCREEN_W - 16, 470), bh = SCREEN_H - 16, iw = bw - 36;
  lv_obj_t *box = popupBox(bw, bh);
  lv_obj_t *title = mkLabel(box, &font_text_20, (String("Zeitplan · ") + (t.cfg["label"] | "")).c_str());
  lv_obj_set_width(title, iw - 80);
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 6);
  scSw = mkSwitch(box, s.isNull() || (s["on"] | true));
  lv_obj_align(scSw, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_add_event_cb(scSw, scSwCb, LV_EVENT_VALUE_CHANGED, nullptr);

  String st = statusLine(), nx = nextText(t);
  String info;
  if (nx == "im Adapter gesperrt") info = "Im Adapter gesperrt (Notfallebene) – freigeben in den Adapter-Einstellungen oder über …schedules…enabled";
  else if (nx.length() && nx != "aus") info = "Nächste Schaltung: " + nx;
  else if (!s.isNull() && !(s["on"] | true)) info = "Zeitplan ist ausgeschaltet";
  if (st.length()) info += String(info.length() ? "\n" : "") + st;
  lv_obj_t *il = mkLabel(box, &font_text_16, info.c_str());
  lv_obj_set_width(il, iw);
  lv_label_set_long_mode(il, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_opa(il, 180, 0);
  lv_obj_align(il, LV_ALIGN_TOP_LEFT, 0, 46);

  lv_obj_t *list = lv_obj_create(box);
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, iw, bh - 36 - 112 - 64);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 112);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, 8, 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  int n = 0;
  if (!s.isNull())
    for (JsonObject r : s["rules"].as<JsonArray>()) {
      String left = daysText(r["d"] | 127) + " · " + whenText(r, true);
      listRow(list, iw, left, actText(t, actOfRule(r)), scRuleCb, n);
      n++;
    }
  if (!n) {
    lv_obj_t *e = mkLabel(list, &font_text_16, "Noch keine Regel. Mit „+ Regel“ z. B. werktags um 6:30 einschalten oder bei Sonnenuntergang ausschalten.");
    lv_obj_set_width(e, iw);
    lv_label_set_long_mode(e, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_opa(e, 150, 0);
  }

  lv_obj_t *add = popupBtn(box, "+ Regel", false, scAddCb);
  lv_obj_set_width(add, (iw - 12) / 2);
  lv_obj_align(add, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *done = popupBtn(box, "Fertig", true, popupCloseCb);
  lv_obj_set_width(done, (iw - 12) / 2);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

bool schedEditable(Tile &t) {
  if (!schedCapable(t.type)) return false;
  JsonObject s = schedOf(t.cfg);
  return s.isNull() ? (t.cfg["schedEdit"] | true) : (s["edit"] | true);
}

void openSchedule(size_t i) {
  if (i >= tiles.size()) return;
  if (!schedEditable(tiles[i])) { toast("Zeitplan ist nur in der Weboberfläche änderbar"); return; }
  feedback();
  askPin([i]() { openSchedEditor(i); });
}

// ---------------- Kachel „Zeitschaltuhr“ ----------------
struct Entry { size_t tile; uint32_t ts; };
static std::vector<Entry> entries(bool withoutPlan = false) {
  std::vector<Entry> v;
  for (size_t i = 0; i < tiles.size(); i++) {
    Tile &t = tiles[i];
    if (!schedCapable(t.type) || pageOf(t.obj) < 0) continue;   // Schnellmenü-Kacheln nicht doppelt
    JsonObject s = schedOf(t.cfg);
    bool has = !s.isNull() && s["rules"].as<JsonArray>().size() > 0;
    if (has == withoutPlan) continue;
    uint32_t ts = 0;
    if (has && (s["on"] | true)) {
      auto it = nextOf.find(String(s["sid"] | ""));
      if (it != nextOf.end()) ts = it->second.ts;
    }
    v.push_back({i, ts});
  }
  std::sort(v.begin(), v.end(), [](const Entry &a, const Entry &b) {
    if (!a.ts != !b.ts) return a.ts != 0;   // mit bekannter Zeit zuerst
    return a.ts < b.ts;
  });
  return v;
}

void timerBuild(Tile &t, const char *label) {
  lv_obj_t *o = t.obj;
  t.icon = mkLabel(o, &font_icon_24, iconGlyph("timer-outline"));
  lv_obj_align(t.icon, LV_ALIGN_TOP_LEFT, 0, 0);
  t.label = mkLabel(o, &font_text_16, *label ? label : "Zeitschaltuhr");
  lv_obj_set_width(t.label, t.pxW - 20 - 30);
  lv_label_set_long_mode(t.label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_opa(t.label, 190, 0);
  lv_obj_align(t.label, LV_ALIGN_TOP_LEFT, 30, 3);
  t.value = mkLabel(o, t.h >= 2 ? &font_text_16 : &font_text_16, "");
  lv_obj_set_width(t.value, t.pxW - 20);
  lv_label_set_long_mode(t.value, t.h >= 2 ? LV_LABEL_LONG_MODE_CLIP : LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_line_space(t.value, 4, 0);
  lv_obj_align(t.value, LV_ALIGN_TOP_LEFT, 0, 32);
}

void timerRefresh(Tile &t) {
  auto v = entries();
  int lines = max(1, (t.pxH - 20 - 32) / 24);
  String txt;
  int n = 0;
  for (auto &e : v) {
    if (n >= lines) break;
    Tile &x = tiles[e.tile];
    String nx = nextText(x, false), lab = x.cfg["label"] | "Kachel";
    String a = "";
    JsonObject s = schedOf(x.cfg);
    auto it = nextOf.find(String(s["sid"] | ""));
    if (it != nextOf.end() && e.ts) a = " " + actText(x, it->second.a);
    if (!nx.length()) nx = "–";
    if (t.w >= 2) txt += nx + " · " + lab + a + "\n";
    else txt += nx + "\n" + lab + a + "\n";
    n += t.w >= 2 ? 1 : 2;
  }
  if (!v.size()) txt = "keine Zeitpläne";
  txt.trim();
  lv_label_set_text(t.value, txt.c_str());
  Snap::dirty(pageOf(t.obj));
}

static void timersRefresh() {
  for (auto &t : tiles)
    if (t.type == T_TIMER) timerRefresh(t);
}

void schedTick() {   // 1 x pro Sekunde: zur vollen Minute die Texte (heute/morgen) erneuern
  static int lastMin = -1;
  time_t now = time(nullptr);
  struct tm a;
  localtime_r(&now, &a);
  if (a.tm_min == lastMin) return;
  lastMin = a.tm_min;
  timersRefresh();
}

// Übersicht aller Zeitpläne (Klick auf die Zeitschaltuhr)
static std::vector<lv_obj_t *> tlSw;
static std::vector<size_t> tlTile;
static void tlOpenCb(lv_event_t *e) { openSchedule((size_t)(intptr_t)lv_event_get_user_data(e)); }
static void tlSwCb(lv_event_t *e) {
  size_t k = (size_t)(intptr_t)lv_event_get_user_data(e);
  if (k >= tlTile.size() || tlTile[k] >= tiles.size()) return;
  bool on = lv_obj_has_state(tlSw[k], LV_STATE_CHECKED);
  size_t ti = tlTile[k];
  askPin([ti, on]() {
    if (ti >= tiles.size()) return;
    Tile &t = tiles[ti];
    JsonObject s = schedEnsure(t);
    s["on"] = on;
    commit(t, on ? "eingeschaltet" : "ausgeschaltet");
    openTimerList();
  });
}
static void tlAddCb(lv_event_t *);

void openTimerList() {
  int bw = min(SCREEN_W - 16, 560), bh = SCREEN_H - 16, iw = bw - 36;
  lv_obj_t *box = popupBox(bw, bh);
  lv_obj_t *title = mkLabel(box, &font_text_20, "Zeitschaltuhr");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 4);
  String st = statusLine();
  lv_obj_t *il = mkLabel(box, &font_text_16, st.length() ? st.c_str() : "Tippe auf einen Eintrag zum Bearbeiten.");
  lv_obj_set_width(il, iw);
  lv_label_set_long_mode(il, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_opa(il, 170, 0);
  lv_obj_align(il, LV_ALIGN_TOP_LEFT, 0, 36);
  lv_obj_t *list = lv_obj_create(box);
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, iw, bh - 36 - 86 - 64);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 86);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, 8, 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  tlSw.clear();
  tlTile.clear();
  auto v = entries();
  for (auto &e : v) {
    Tile &x = tiles[e.tile];
    JsonObject s = schedOf(x.cfg);
    String nx = nextText(x);
    if (!nx.length()) nx = String(s["rules"].as<JsonArray>().size()) + " Regel" + (s["rules"].as<JsonArray>().size() == 1 ? "" : "n");
    lv_obj_t *row = listRow(list, iw, String(x.cfg["label"] | "Kachel"), "", tlOpenCb, e.tile);
    lv_obj_t *sub = mkLabel(row, &font_text_16, nx.c_str());
    lv_obj_set_style_text_opa(sub, 170, 0);
    lv_obj_align(sub, LV_ALIGN_RIGHT_MID, -76, 0);
    lv_obj_t *lab = lv_obj_get_child(row, 0);
    lv_obj_set_width(lab, iw - 24 - 76 - 170);
    lv_obj_t *sw = mkSwitch(row, s["on"] | true);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(sw, tlSwCb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)tlSw.size());
    tlSw.push_back(sw);
    tlTile.push_back(e.tile);
  }
  if (!v.size()) {
    lv_obj_t *e = mkLabel(list, &font_text_16, "Noch keine Zeitpläne. „+ Kachel“ wählt eine Kachel aus, oder lange auf eine Kachel drücken.");
    lv_obj_set_width(e, iw);
    lv_label_set_long_mode(e, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_opa(e, 150, 0);
  }
  lv_obj_t *add = popupBtn(box, "+ Kachel", false, tlAddCb);
  lv_obj_set_width(add, (iw - 12) / 2);
  lv_obj_align(add, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *done = popupBtn(box, "Fertig", true, popupCloseCb);
  lv_obj_set_width(done, (iw - 12) / 2);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
}

// Kachel ohne Zeitplan auswählen
static void tlPickCb(lv_event_t *e) { openSchedule((size_t)(intptr_t)lv_event_get_user_data(e)); }
static void tlBackCb(lv_event_t *) { openTimerList(); }
static void tlAddCb(lv_event_t *) {
  int bw = min(SCREEN_W - 16, 560), bh = SCREEN_H - 16, iw = bw - 36;
  lv_obj_t *box = popupBox(bw, bh);
  lv_obj_t *title = mkLabel(box, &font_text_20, "Zeitplan für welche Kachel?");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 4);
  lv_obj_t *list = lv_obj_create(box);
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, iw, bh - 36 - 44 - 64);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 44);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, 8, 0);
  auto v = entries(true);
  JsonArray pages = Layout::doc()["pages"];
  for (auto &e : v) {
    Tile &x = tiles[e.tile];
    if (!schedEditable(x)) continue;
    int p = pageOf(x.obj);
    String pt = p >= 0 ? String(pages[p]["title"] | ("Seite " + String(p + 1)).c_str()) : String("");
    listRow(list, iw, String(x.cfg["label"] | "Kachel"), pt, tlPickCb, e.tile);
  }
  if (!v.size()) {
    lv_obj_t *e = mkLabel(list, &font_text_16, "Keine passende Kachel (Schalter, Taster, Szene, Regler, Rollladen, Thermostat, Farbkreis).");
    lv_obj_set_width(e, iw);
    lv_label_set_long_mode(e, LV_LABEL_LONG_MODE_WRAP);
  }
  lv_obj_t *back = popupBtn(box, "Zurück", false, tlBackCb);
  lv_obj_set_width(back, (iw - 12) / 2);
  lv_obj_align(back, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

// für die Weboberfläche: nächste Schaltungen, wie vom Adapter gemeldet
void schedJson(JsonObject o) {
  JsonArray off = o["off"].to<JsonArray>();
  for (auto &s : lockedSids) off.add(s);
  JsonObject n = o["n"].to<JsonObject>();
  for (auto &kv : nextOf) {
    JsonObject x = n[kv.first].to<JsonObject>();
    x["ts"] = kv.second.ts;
    x["a"] = kv.second.a;
    x["r"] = kv.second.r;
  }
  if (adapterNote.length()) o["note"] = adapterNote;
  o["known"] = infoAt != 0;
  o["adapter"] = Link::adapterConnected();
}

}  // namespace Gui
