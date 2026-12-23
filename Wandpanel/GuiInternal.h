#pragma once
// Gemeinsame Teile der Oberfläche (nur für Gui*.cpp)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <lvgl.h>
#include <functional>
#include <vector>

LV_FONT_DECLARE(font_text_16);
LV_FONT_DECLARE(font_text_20);
LV_FONT_DECLARE(font_text_28);
LV_FONT_DECLARE(font_num_48);
LV_FONT_DECLARE(font_num_96);
LV_FONT_DECLARE(font_icon_24);
LV_FONT_DECLARE(font_icon_40);

namespace Gui {

// Farben des aktuellen Designs (dunkel/hell, aus layout.theme)
struct Theme {
  uint32_t bg, header, tile, tilePr, text, btn, onText, accent, red;
  uint8_t tileOpa = 255;   // Deckkraft der Kacheln (für Hintergrundbild)
  bool light = false;
  bool bgImage = false;
};
extern Theme th;

enum TileType : uint8_t { T_VALUE, T_SWITCH, T_BUTTON, T_THERMO, T_CLOCK, T_TEXT,
                          T_SLIDER, T_SHUTTER, T_COLOR, T_CHART, T_SCENE, T_WHEEL, T_GOTO, T_ALARM, T_IMAGE, T_TIMER };

// Eine Linie im Verlaufsdiagramm (bis zu 5 je Kachel)
struct ChartLine {
  String state, name, unit;
  uint32_t color = 0;
  bool right = false;                  // rechte Skala
  lv_chart_series_t *ser = nullptr;
  lv_obj_t *leg = nullptr;             // Legende: Name und aktueller Wert
};
static const int CHART_LINES = 5;

struct Tile {
  TileType type;
  JsonObject cfg;
  lv_obj_t *obj = nullptr, *icon = nullptr, *label = nullptr, *value = nullptr, *sub = nullptr;
  lv_obj_t *iconOff = nullptr;         // eigenes Icon für „aus“ (Schalter, Taster mit Rückmeldung)
  lv_obj_t *ctrl = nullptr;            // Regler, Balken, Diagramm oder Farbfeld
  lv_chart_series_t *ser = nullptr;
  String state, target, fb, ct;
  String mode, power;                  // Thermostat: Betriebsart, Ein/Aus
  lv_obj_t *extra = nullptr;           // Thermostat: Anzeige der Betriebsart
  float zoomH = 0;                     // Diagramm: per Pinch gewählter Zeitraum (0 = eingestellt)
  std::vector<ChartLine> lines;        // Diagramm: Linien (die erste ist state)
  int w = 1, h = 1;
  int pxW = 0, pxH = 0;
  bool narrow = false;                 // schmale Kachel (unter NARROW_W): vereinfachter Aufbau, kleinere Schrift
  double div = 1;                      // Regler: Ganzzahl = Wert * div
  bool dragging = false;
  uint32_t txt = 0;                    // Schriftfarbe (Vorgabe, eigene oder passend zur Hintergrundfarbe)
  uint32_t iconCol = 0, iconOffCol = 0;   // Icon, im Zustand „aus“ (Zustand „an“ ohne eigene Farbe: th.onText)
  bool iconOwn = false;                // iconCol ist im Designer festgelegt
  String lock;                         // Datenpunkt, der die Kachel sperrt
  lv_obj_t *lockBox = nullptr;         // Abdeckung, solange gesperrt
  String sig;                          // Alarmanlage, Bild: zuletzt gezeichneter Stand
  String pic;                          // Bild: Schlüssel in GuiImage.cpp
};

extern std::vector<Tile> tiles;

// Hilfen (GuiTiles.cpp)
lv_obj_t *mkLabel(lv_obj_t *parent, const lv_font_t *font, const char *txt = "");
lv_obj_t *mkIcon(lv_obj_t *parent, const char *name, bool big);
void setIconColor(lv_obj_t *icon, uint32_t color);
const char *iconGlyph(const char *name);
uint32_t parseColor(const char *s, uint32_t def);
String numToSend(double d);
void emitSet(const String &id, const String &val);
uint32_t hsv2rgb(float h, float s, float v);
// Farbkreis (GuiTiles.cpp), auch für das Fenster
const lv_image_dsc_t *wheelImage(int d);
void wheelPlace(lv_obj_t *img, lv_obj_t *mark, float h, float s);
void wheelHit(lv_obj_t *img, float &h, float &s);
void wheelSend(const String &id, float h, float s, bool force);
lv_obj_t *wheelMarker(lv_obj_t *parent, int size);
bool wheelIsOn(Tile &t);
void wheelPower(Tile &t, bool on);
void openWheelPicker(size_t i);
void rgb2hs(uint32_t rgb, float &h, float &s);
void setSetHandler(std::function<void(const String &, const String &)> *h);
void runActions(const char *actions);          // "id=wert" je Zeile oder mit ; getrennt, "page=2"
void buildTile(lv_obj_t *page, JsonObject c, int cellW, int cellH, int gap, int top);
void refreshTile(Tile &t);
void pressTick(bool end = false);               // Hervorhebung gedrückter Kacheln, aus Gui::loop
void pressForget();                            // vor dem Neuaufbau: die Kachel gibt es gleich nicht mehr
static const int NARROW_W = 106;               // px; ab 5 Spalten bei 480, ab 7 Spalten bei 800 Breite
void clockTile(Tile &t, const char *hm, const char *date, const char *shortDate);   // Uhr-Kachel füllen
void tilesTick();                              // Verlaufsdiagramme aufzeichnen (1 x pro Sekunde)
void initTileStyles();
void applyThemeToStyles();
void feedback();                               // Klickton

// Alarmanlage (GuiAlarm.cpp)
struct AlarmMode { String kind, cmd, fb, label, pin; };   // kind: off, home, away, night
struct AlarmView {
  String text, sub, kind;              // Zustand, Hinweis oben rechts, bestätigter Modus
  const char *brief = nullptr;         // kürzerer Text für schmale Kacheln
  const char *icon = "";
  uint32_t color = 0, subColor = 0;
  bool alarm = false, wait = false, entry = false;   // Alarm ausgelöst; Countdown; Eingangsverzögerung
};
std::vector<AlarmMode> alarmModes(JsonObject c);
AlarmView alarmView(Tile &t);
bool alarmHas(Tile &t, const String &id);      // gehört der Datenpunkt zu dieser Kachel?
void alarmValue(Tile &t, const String &id);    // neuer Wert
void alarmTick();                              // alle 500 ms: Blinken, Zeitüberschreitung, Verbindung
bool alarmRinging();
void openAlarm(size_t tileIdx);
void alarmPopupClosed();

// Zeitpläne und Zeitschaltuhr (GuiSched.cpp); ausgeführt werden sie im ioBroker-Adapter
bool schedCapable(TileType t);                 // Kacheltyp kann einen Zeitplan haben
bool schedEditable(Tile &t);                   // am Panel bearbeitbar (Designer: „am Panel ändern“)
void schedBadge(Tile &t);                      // Uhr-Symbol, solange ein Zeitplan aktiv ist
void openSchedule(size_t tileIdx);             // Zeitplan bearbeiten (fragt ggf. die PIN)
void openTimerList();                          // Übersicht aller Zeitpläne
void timerBuild(Tile &t, const char *label);   // Kachel „Zeitschaltuhr“
void timerRefresh(Tile &t);
void schedTick();                              // 1 x pro Sekunde
void schedJson(JsonObject o);                  // für /api/sched

// Bild-Kachel (GuiImage.cpp)
void imageBuild(Tile &t, const char *label, const lv_font_t *font);
void imageRefresh(Tile &t);
void imageValue(const String &id);             // neuer Wert: Bild neu laden
void imageTick();                              // aus Gui::loop
// Für die Seitenbilder (Snap.cpp), alles in Gui.cpp
lv_obj_t *pageObj(int page);
void pageBgRows(int page, int y, int h, uint16_t *out);   // Hintergrund einer Seite, Bildschirmzeilen
int pageOf(lv_obj_t *tile);                    // Seite einer Kachel, -1 = Schnellmenü (Gui.cpp)
void emitOnly(const String &id, const String &val);   // senden, ohne den Wert gleich anzuzeigen

// Fenster (GuiPopup.cpp)
void confirm(const String &text, std::function<void()> yes);
void openColorPicker(size_t tileIdx);
void openPositionPicker(size_t tileIdx);
void openThermoPicker(size_t tileIdx);
void thermoPopupRefresh(size_t tileIdx);       // nach Wertänderung, falls das Fenster offen ist
// Thermostat: Betriebsarten aus "modes" ("OFF=Aus;HEAT=Heizen"), aktueller Zustand
std::vector<std::pair<String, String>> thermoModes(JsonObject c);
String thermoModeLabel(Tile &t);
bool thermoIsOff(Tile &t);
void thermoStep(size_t tileIdx, int dir);      // Sollwert um einen Schritt ändern
void closePopup();
bool popupOpen();
lv_obj_t *popupBox(int w, int h);
lv_obj_t *popupBtn(lv_obj_t *parent, const char *txt, bool primary, lv_event_cb_t cb);
lv_obj_t *popupSlider(lv_obj_t *parent, int w, int32_t mn, int32_t mx, lv_event_cb_t cb);
void popupCloseCb(lv_event_t *);

// Schnellmenü (GuiMenu.cpp)
void menuBuild(lv_obj_t *scr, lv_obj_t *hdr);
void menuOpen();
void menuClose(bool anim = true);
bool menuIsOpen();
void menuTick();                               // 1 x pro Sekunde
// Zifferntastatur; check liefert "" = richtig, sonst die Meldung
void pinPad(const char *title, std::function<String(const String &)> check, std::function<void()> ok);
void pinPadTick();        // ohne Eingabe nach 30 s schließen
void pinPadClosed();
void askPin(std::function<void()> ok);         // fragt die PIN, falls eingestellt
void openWifi();
void openUpdate();
extern bool forcedOff;                         // "Bildschirm aus" aus dem Menü
extern uint32_t cleaningUntil;                 // Putzmodus bis millis()
void startCleaning();                          // Putzmodus (30 s Touch-Sperre)
// Diagramme
void openChartPicker(size_t tileIdx);
void chartPopupRefresh(const String &state);   // nach neuen Daten, falls das Fenster offen ist
void pinchAt(int16_t x, int16_t y, int dir);   // +1 = auseinander (Zeitraum kürzer), -1 = zusammen
bool chartPopupZoom(int dir);                  // false: Fenster nicht offen
void chartsSecond();                           // jede Sekunde aus Gui::loop
float chartCfgHours(Tile &t);
float chartHours(Tile &t);
float chartMaxHours(Tile &t);                  // größter Zeitraum, für den es Daten geben kann
float chartZoomStep(Tile &t, float cur, int dir);
String chartRangeText(float hours);
bool chartSeries(Tile &t, size_t line, float hours, int n, std::vector<float> &out);
// Werte aller Linien holen, Skalen setzen und zeichnen; liefert die Anzahl Punkte.
// rng: Bereich links/rechts (mn, mx) für Beschriftungen, rightUsed: rechte Skala belegt
int chartDraw(Tile &t, lv_obj_t *chart, float hours, int n, std::vector<std::vector<float>> &vals,
              float rng[2][2] = nullptr, bool *rightUsed = nullptr);
bool chartHasState(Tile &t, const String &state);
String chartLineName(Tile &t, size_t line);
void chartLegendItem(lv_obj_t *parent, uint32_t color, lv_obj_t **label, int width);
void chartTileZoom(size_t tileIdx, float hours);

// Bilder (Assets.cpp)
namespace Assets {
  const lv_image_dsc_t *background();          // nullptr, wenn keins hochgeladen
  const lv_image_dsc_t *icon(const char *name);   // eigenes Icon "u:name" (A8, 40x40)
  bool hasPageBackground(const char *name);                // gibt es das Bild? (ohne es zu laden)
  const lv_image_dsc_t *pageBackground(const char *name);   // Seiten-Hintergrund /bg/<name>.rgb565
  bool pageBackgroundRows(const char *name, int y, int h, uint16_t *out);   // einzelne Zeilen, ohne das Bild zu laden
  void invalidate();                           // nach Upload/Löschen
}

}  // namespace Gui
