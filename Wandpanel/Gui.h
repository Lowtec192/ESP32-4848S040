#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <functional>

// Oberfläche auf dem Panel (LVGL 9)
namespace Gui {
  using SetHandler = std::function<void(const String &id, const String &val)>;
  using PageHandler = std::function<void(int page)>;

  void begin();
  void loop();                        // LVGL + Bildschirmschoner + Uhr

  void rebuild();                     // nach Layout-Änderung neu aufbauen
  void reloadAssets();
  void backgroundChanged();           // neues Bild von picsum.photos                // nach Upload von Hintergrund/Icons
  void showSetup(const String &apSsid, const String &ip);   // WLAN-Einrichtung mit QR-Code
  void showMain();
  void showPage(int page, bool anim = true);
  int page();
  int pageCount();

  void onSet(SetHandler h);           // Kachel will einen Wert setzen
  void onPage(PageHandler h);         // Seite wurde gewechselt
  void onPalm(std::function<void()> h);   // flache Hand erkannt (für den Adapter)
  void onValue(const String &id, const String &val);   // neuer Wert -> Kacheln aktualisieren

  void setStatus(bool wifi, int rssi, bool link);
  void applyRotation();
  void wake();                        // Bildschirm aufwecken (Touch, Adapter, ...)
  void screenOff();                   // Beleuchtung aus, bis zur nächsten Berührung oder wake()
  uint8_t sleepLevel();               // 0 = an, 1 = gedimmt, 2 = aus
  void toast(const String &text, uint32_t ms = 2500);
  void progress(const String &title, int pct);   // Vollbild-Fortschritt (Update), pct < 0 = ausblenden

  void closeOverlays();
  void remoteTouch(int x, int y, bool down);   // Bedienung aus der Weboberfläche (logische Koordinaten)
  // Texte des Uhren-Schoners (für die Uhr aus Matrix-Zeichen)
  void saverInfo(String &time, String &date, String &val, uint32_t &accent);               // Fenster und Schnellmenü schließen (vor Vollbild-Anzeigen)
  void offerRestore();                // Sicherung von der SD-Karte anbieten (nur bei frischem Panel)
  void offerStoreRestore(int id, const String &name, uint32_t time, bool same);   // Sicherung aus dem ioBroker-Adapter
  void historyArrived(const String &state);   // Verlauf vom Adapter da: Diagramme neu zeichnen (leer = alle)

  uint16_t swipeFrameMs();            // Zeit je Bild beim letzten Wischen in ms, 0 = noch nicht gewischt
  bool swipeFast();                   // … mit fertigen Seitenbildern (Snap.h)
  bool swiping();                     // Finger liegt auf oder eine Seite bewegt sich

  void schedJson(JsonObject o);                       // nächste Schaltzeiten für /api/sched
  void schedMessage(JsonDocument &d);                 // {"t":"sched",..} vom Adapter: nächste Schaltzeiten
  // Bild-Kachel (GuiImage.cpp)
  void imageMessage(JsonDocument &d);                 // {"t":"img",..} vom Adapter
  String imageExpect(int n, size_t len);              // Übertragung beginnt; "" = annehmen, sonst Fehlertext
  bool imageDeliver(int n, int w, int h, const String &cf, const String &tag, uint8_t *buf, size_t len);   // übernimmt buf

  String formatTileValue(const char *raw, int decimals, const char *unit, const char *map);
}
