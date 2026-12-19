// Kachel „Alarmanlage“: Bedienteil für eine Alarmanlage in ioBroker.
//
// Grundregel: Angezeigt wird nur, was die Anlage zurückmeldet, nie der eigene Befehl. Nach dem Schalten steht dort
// „wird geschaltet …“; bleibt die Bestätigung aus, „keine Rückmeldung“. Ohne Verbindung ist der Zustand unbekannt.
//
// Felder: state = Befehl, fb = Zustand, trig = Alarm, rest = Restzeit in s, open = offene Melder, fault = Störung,
// arming = Zustandswerte für „wird scharf“, alarmModes = [{"k":"off|home|away|night","cmd","fb","label"}],
// pinArm = PIN auch zum Scharfschalten, stay = bei Alarm nicht auf die Seite springen.
// Die PIN steht in den Einstellungen (alarmPin), nicht im Layout.
#include "GuiInternal.h"
#include "Gui.h"
#include "config.h"
#include "Settings.h"
#include "Values.h"
#include "Link.h"
#include "Matrix.h"
#include "Boot.h"
#include "Sd.h"
#include <Preferences.h>
#include <map>

namespace Gui {

static const uint32_t CONFIRM_MS = 8000;   // so lange darf die Anlage für die Bestätigung brauchen
static const uint32_t COL_OFF = 0x5cb85c, COL_WAIT = 0xf0a030;

// Laufender Zustand je Anlage (Befehls-Datenpunkt), bleibt beim Neuaufbau der Oberfläche erhalten
struct Run {
  String want;               // erwarteter Zustand: Art des angeforderten Modus ("off", "home" …), leer = nichts offen
  uint32_t since = 0;
  bool failed = false;
  bool ringing = false;
};
static std::map<String, Run> runs;

static String cfgStr(Tile &t, const char *k) { return String(t.cfg[k] | ""); }
static String cfgVal(Tile &t, const char *k) {
  String id = cfgStr(t, k);
  return id.length() ? Values::get(id, "") : String();
}

std::vector<AlarmMode> alarmModes(JsonObject c) {
  std::vector<AlarmMode> v;
  for (JsonObject m : c["alarmModes"].as<JsonArray>()) {
    AlarmMode a;
    a.kind = m["k"] | "away";
    a.cmd = m["cmd"].as<String>();
    if (m["cmd"].isNull()) a.cmd = "";
    a.fb = m["fb"] | "";
    if (!a.fb.length()) a.fb = a.cmd;
    a.label = m["label"] | "";
    if (a.cmd.length()) v.push_back(a);
  }
  if (v.empty()) v = {{"off", "0", "0", ""}, {"away", "1", "1", ""}, {"home", "2", "2", ""}, {"night", "3", "3", ""}};
  for (auto &a : v)
    if (!a.label.length())
      a.label = a.kind == "off" ? "Unscharf" : a.kind == "home" ? "Intern scharf" : a.kind == "night" ? "Nachtruhe" : "Extern scharf";
  return v;
}

// steht der Wert in einer Liste wie "1,3"?
static bool inList(const String &list, const String &val) {
  int pos = 0;
  while (pos <= (int)list.length()) {
    int e = list.indexOf(',', pos);
    if (e < 0) e = list.length();
    String p = list.substring(pos, e);
    p.trim();
    if (p.length() && p.equalsIgnoreCase(val)) return true;
    pos = e + 1;
  }
  return false;
}

// Text aus „offene Melder“ bzw. „Störung“: leer, wenn nichts anliegt. Erlaubt sind Anzahl, Ja/Nein und Text
static String listText(const String &raw, const char *one) {
  String v = raw;
  v.trim();
  String l = v;
  l.toLowerCase();
  if (!l.length() || l == "false" || l == "null" || l == "[]" || l == "-" || l == "–" || l == "keine" || l == "none" || l == "nein")
    return "";
  double d;
  if (Values::toNumber(v, d)) return d == 0 ? String("") : String((int)d) + " " + one;
  if (Values::isTrue(v)) return one;
  return v;
}
static String openText(Tile &t) { return listText(cfgVal(t, "open"), "offen"); }
static String faultText(Tile &t) { return listText(cfgVal(t, "fault"), "Störung"); }

static const char *iconOf(const String &kind) {
  return kind == "off" ? "shield-off-outline" : kind == "home" ? "shield-home" : kind == "night" ? "shield-moon" : "shield-lock";
}

AlarmView alarmView(Tile &t) {
  AlarmView v;
  Run &r = runs[t.state];
  v.icon = "shield-outline";
  v.color = t.txt;
  String fault = faultText(t), open = openText(t);
  if (fault.length()) { v.sub = "Störung"; v.subColor = th.red; }
  else if (open.length()) { v.sub = open.length() <= 10 ? open : String("offen"); v.subColor = COL_WAIT; }

  if (!Link::adapterConnected()) {   // gemerkte Werte können überholt sein
    v.text = "keine Verbindung";
    v.brief = "offline";
    v.sub = "";
    return v;
  }
  auto modes = alarmModes(t.cfg);
  String raw = t.fb.length() ? Values::get(t.fb, "") : String();
  raw.trim();
  double rest = 0;
  if (!Values::toNumber(cfgVal(t, "rest"), rest) || rest < 0) rest = 0;
  const AlarmMode *m = nullptr;
  for (auto &a : modes)
    if (raw.length() && inList(a.fb, raw)) { m = &a; break; }
  bool arming = raw.length() && inList(cfgStr(t, "arming"), raw);

  if (Values::isTrue(cfgVal(t, "trig"))) {
    v.alarm = true;
    v.icon = "shield-alert";
    v.text = "ALARM";
    v.sub = r.want.length() ? "schaltet …" : r.failed ? "keine Antwort" : "";
    return v;
  }
  if (m) v.kind = m->kind;
  if (r.want.length()) {
    v.icon = "shield-sync";
    v.color = COL_WAIT;
    v.text = "wird geschaltet …";
    v.brief = "schaltet …";
    v.kind = "";
  } else if (r.failed) {
    v.icon = "shield-alert";
    v.color = th.red;
    v.text = "keine Rückmeldung";
    v.brief = "keine Antwort";
    v.kind = "";
  } else if (!t.fb.length()) {
    v.text = "Rückmeldung fehlt";
    v.brief = "einrichten";
  } else if (arming || (m && m->kind == "off" && rest > 0)) {   // Ausgangsverzögerung
    v.icon = "shield-sync";
    v.color = COL_WAIT;
    v.wait = true;
    v.text = rest > 0 ? "scharf in " + String((int)rest) + " s" : String("wird scharf …");
  } else if (m && rest > 0) {   // Eingangsverzögerung: jetzt unscharf schalten
    v.icon = "shield-alert";
    v.color = COL_WAIT;
    v.wait = v.entry = true;
    v.text = "noch " + String((int)rest) + " s";
  } else if (m) {
    v.icon = iconOf(m->kind);
    v.color = m->kind == "off" ? COL_OFF : th.red;
    v.text = m->label;
  } else {
    v.text = raw.length() ? "Zustand " + raw : String("–");
  }
  return v;
}

bool alarmHas(Tile &t, const String &id) {
  if (t.type != T_ALARM || !id.length()) return false;
  for (const char *k : {"trig", "rest", "open", "fault"})
    if (id == (t.cfg[k] | "")) return true;
  return false;
}

static size_t alTile = (size_t)-1;
static lv_obj_t *alState = nullptr, *alInfo = nullptr, *alBtns = nullptr;
void alarmPopupClosed() { alState = alInfo = alBtns = nullptr; }

static void popupRefresh() {
  if (!alState || alTile >= tiles.size()) return;
  Tile &t = tiles[alTile];
  AlarmView v = alarmView(t);
  lv_label_set_text(alState, v.text.c_str());
  lv_obj_set_style_text_color(alState, lv_color_hex(v.alarm ? th.red : v.color == t.txt ? th.text : v.color), 0);
  String fault = faultText(t), open = openText(t), s;
  if (fault.length()) s = fault == "Störung" ? fault : "Störung: " + fault;
  if (open.length()) s += (s.length() ? "\n" : "") + (open == "offen" ? String("Melder offen") : "Offen: " + open);
  if (!settings.alarmPin.length()) s += String(s.length() ? "\n" : "") + "Keine Alarm-PIN gesetzt";
  lv_label_set_text(alInfo, s.c_str());
  auto modes = alarmModes(t.cfg);
  for (size_t k = 0; k < modes.size() && k < lv_obj_get_child_count(alBtns); k++) {
    bool on = modes[k].kind == v.kind && v.text == modes[k].label;
    lv_obj_t *b = lv_obj_get_child(alBtns, k);
    lv_obj_set_style_bg_color(b, lv_color_hex(on ? th.accent : th.btn), 0);
    lv_obj_set_style_text_color(b, lv_color_hex(on ? th.onText : th.text), 0);
  }
}

// Flanke des Alarms: aufwecken und die Kachel zeigen
static void ring(Tile &t) {
  bool on = Values::isTrue(cfgVal(t, "trig"));
  Run &r = runs[t.state];
  if (on == r.ringing) return;
  r.ringing = on;
  if (!on) return;
  Boot::skip();
  if (Matrix::running() && !Matrix::saverRunning()) Matrix::stopLocal(100);
  wake();
  if (t.cfg["stay"] | false) return;
  int p = pageOf(t.obj);
  if (p < 0) { if (!popupOpen()) menuOpen(); }   // Kachel liegt im Schnellmenü
  else { menuClose(false); showPage(p, false); }
}

void alarmValue(Tile &t, const String &id) {
  Run &r = runs[t.state];
  if (id == t.fb) {
    String raw = Values::get(t.fb, "");
    raw.trim();
    r.failed = false;
    if (r.want.length()) {
      bool ok = r.want != "off" && inList(cfgStr(t, "arming"), raw);   // „wird scharf“ bestätigt den Befehl auch
      for (auto &a : alarmModes(t.cfg))
        if (a.kind == r.want && inList(a.fb, raw)) ok = true;
      if (ok) r.want = "";
    }
  }
  ring(t);
  if (alState && alTile < tiles.size() && &tiles[alTile] == &t) popupRefresh();
}

bool alarmRinging() {
  if (!Link::adapterConnected()) return false;
  for (auto &t : tiles)
    if (t.type == T_ALARM && Values::isTrue(cfgVal(t, "trig"))) return true;
  return false;
}

void alarmTick() {
  static uint32_t last = 0;
  if (millis() - last < 500) return;
  last = millis();
  bool any = false;
  for (auto &t : tiles) {
    if (t.type != T_ALARM) continue;
    any = true;
    Run &r = runs[t.state];
    if (r.want.length() && millis() - r.since > CONFIRM_MS) {
      r.want = "";
      r.failed = true;
      Events::add("Alarmanlage: keine Rückmeldung auf den Befehl");
    }
    refreshTile(t);
  }
  if (any) popupRefresh();
}

// ---------------- PIN ----------------
// Nach 5 falschen Eingaben in Folge 1 min Sperre, danach bei jeder weiteren doppelt so lang (höchstens 15 min).
// Die Anzahl liegt im NVS: Strom aus und wieder an hebt die Sperre nicht auf.
static int fails = -1;
static uint32_t lockFrom = 0, lockMs = 0;

static void storeFails(int n) {
  fails = n;
  Preferences p;
  if (!p.begin("alarm", false)) return;
  p.putUChar("fails", n);
  p.end();
}
static void startLock() {
  lockMs = 60000UL << min(fails - 5, 4);
  if (lockMs > 900000UL) lockMs = 900000UL;
  lockFrom = millis();
}
static int lockLeft() {   // Sekunden
  if (fails < 0) {
    Preferences p;
    fails = 0;
    if (p.begin("alarm", true)) { fails = p.getUChar("fails", 0); p.end(); }
    if (fails >= 5) startLock();
  }
  if (!lockMs) return 0;
  uint32_t e = millis() - lockFrom;
  if (e >= lockMs) { lockMs = 0; return 0; }
  return (lockMs - e + 999) / 1000;
}
static String lockMsg(int s) { return s > 90 ? "gesperrt, noch " + String((s + 59) / 60) + " min" : "gesperrt, noch " + String(s) + " s"; }

static String checkPin(const String &in) {
  int left = lockLeft();
  if (left) return lockMsg(left);
  if (in == settings.alarmPin) {
    if (fails) storeFails(0);
    return "";
  }
  storeFails(min(fails + 1, 250));
  Events::add("Alarmanlage: falsche PIN (%d. Versuch)", fails);
  if (fails >= 5) { startLock(); return lockMsg(lockLeft()); }
  return "PIN falsch";
}

// ---------------- Schalten ----------------
static Tile *tileOf(const String &state) {   // die Oberfläche kann inzwischen neu aufgebaut sein
  for (auto &t : tiles)
    if (t.type == T_ALARM && t.state == state) return &t;
  return nullptr;
}

static void send(const String &state, const AlarmMode &m) {
  Tile *t = tileOf(state);
  if (!t || t->lockBox) return;
  if (!Link::adapterConnected()) { toast("Keine Verbindung zu ioBroker"); return; }
  Run &r = runs[state];
  r.want = m.kind;
  r.since = millis();
  r.failed = false;
  emitOnly(state, m.cmd);   // ohne den Wert hier schon zu übernehmen
  feedback();
  refreshTile(*t);
}

static void command(size_t i, const AlarmMode &m) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  const String state = t.state;
  const bool off = m.kind == "off", pin = settings.alarmPin.length() > 0;
  if (!Link::adapterConnected()) { closePopup(); toast("Keine Verbindung zu ioBroker"); return; }
  auto go = [state, m]() { send(state, m); };
  if (off) {
    if (pin) pinPad("PIN zum Unscharfschalten", checkPin, go);
    else confirm("Alarmanlage unscharf schalten?", go);
    return;
  }
  std::function<void()> next = go;
  if (pin && (t.cfg["pinArm"] | false)) next = [m, go]() { pinPad(("PIN: " + m.label).c_str(), checkPin, go); };
  String open = openText(t);
  if (open.length()) {
    if (open.length() > 70) open = open.substring(0, 70) + " …";
    confirm((open == "offen" ? String("Es sind Melder offen.") : "Offen: " + open) + "\nTrotzdem scharf schalten?", next);
  } else {
    closePopup();
    next();
  }
}

static void modeCb(lv_event_t *e) {
  size_t k = (size_t)lv_event_get_user_data(e);
  if (alTile >= tiles.size()) return;
  auto modes = alarmModes(tiles[alTile].cfg);
  if (k < modes.size()) command(alTile, modes[k]);
}

void openAlarm(size_t i) {
  if (i >= tiles.size()) return;
  Tile &t = tiles[i];
  if (!t.state.length()) { toast("Kein Datenpunkt für den Befehl eingerichtet"); return; }
  auto modes = alarmModes(t.cfg);
  AlarmView v = alarmView(t);
  if (v.alarm || v.entry)   // jetzt zählt jede Sekunde: gleich zum Unscharfschalten
    for (auto &m : modes)
      if (m.kind == "off") { command(i, m); return; }

  const int rows = (modes.size() + 1) / 2;
  lv_obj_t *box = popupBox(440, min(SCREEN_H - 16, 36 + 34 + 12 + 62 + rows * 78 + 10 + 52 + 12));
  alTile = i;
  lv_obj_t *title = mkLabel(box, &font_text_20, t.cfg["label"] | "Alarmanlage");
  lv_obj_set_size(title, 190, lv_font_get_line_height(&font_text_20));
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
  alState = mkLabel(box, &font_text_20, "");
  lv_obj_align(alState, LV_ALIGN_TOP_RIGHT, 0, 0);
  alInfo = mkLabel(box, &font_text_16, "");
  lv_obj_set_size(alInfo, 404, 62);
  lv_label_set_long_mode(alInfo, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_color(alInfo, lv_color_hex(COL_WAIT), 0);
  lv_obj_set_pos(alInfo, 0, 36);
  alBtns = lv_obj_create(box);
  lv_obj_remove_style_all(alBtns);
  lv_obj_set_size(alBtns, 404, rows * 78);
  lv_obj_set_pos(alBtns, 0, 104);
  for (size_t k = 0; k < modes.size(); k++) {
    lv_obj_t *b = popupBtn(alBtns, modes[k].label.c_str(), false, modeCb);
    lv_obj_remove_event_cb(b, modeCb);
    lv_obj_add_event_cb(b, modeCb, LV_EVENT_CLICKED, (void *)k);
    lv_obj_set_size(b, 197, 70);
    lv_obj_set_pos(b, (k % 2) * 207, (k / 2) * 78);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    lv_obj_set_size(l, 142, lv_font_get_line_height(&font_text_20));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 48, 0);
    lv_obj_t *ic = mkLabel(b, &font_icon_24, iconGlyph(iconOf(modes[k].kind)));
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 14, 0);
  }
  lv_obj_t *done = popupBtn(box, "Schließen", false, popupCloseCb);
  lv_obj_set_width(done, 160);
  lv_obj_align(done, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  popupRefresh();
}

}  // namespace Gui
