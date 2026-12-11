#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Alle Einstellungen, gespeichert im NVS (Preferences)
struct Settings {
  // Netzwerk
  String name = "Wandpanel";      // Anzeigename
  String hostname;                // leer = wandpanel-xxxxxx
  String ssid, wifiPass;
  String ntp = "pool.ntp.org";
  String tz = "CET-1CEST,M3.5.0,M10.5.0/3";
  // Zugang
  String webUser = "admin";
  String webPass;                 // leer = kein Login
  String apiKey;                  // leer = Adapter/REST ohne Schlüssel
  String menuPin;                 // PIN für WLAN/Update am Panel, leer = keine
  // Anzeige
  uint8_t brightness = 80;        // 5..100 %
  uint8_t dimBrightness = 15;     // 0..100 % (0 = aus)
  uint16_t dimAfter = 60;         // s, 0 = nie
  uint16_t offAfter = 0;          // s, 0 = nie
  uint16_t homeAfter = 120;       // s bis zurück zur ersten Seite, 0 = nie
  uint8_t rotation = 0;           // 0..3 (je 90°)
  bool decimalComma = true;
  uint8_t pclkMHz = 12;           // Pixeltakt 6..16 MHz (Neustart)
  uint8_t bounceLines = 30;
  // Hintergrundbeleuchtung: der LED-Treiber verträgt nur niedrige PWM-Frequenzen sauber
  uint16_t blFreq = 200;          // Hz (abgeglichen auf dem Panel von Lowtec)
  uint8_t blMin = 3;              // Tastgrad in %, ab dem es sichtbar leuchtet (1 % Helligkeit)
  uint8_t blMax = 100;            // Tastgrad in % für 100 % Helligkeit
  bool blFade = true;             // weich überblenden
  // Patsch-Geste (flache Hand auf dem Display)
  String palmAction;              // "" aus, off, clean, home, page, actions
  uint8_t palmPage = 1;           // für "page" (1 = erste Seite)
  String palmActions;             // für "actions": id=wert je Zeile
  uint8_t palmPoints = 4;         // ab so vielen Berührungspunkten
  uint16_t palmSize = 0;          // oder ab dieser Kontaktfläche (0 = nicht auswerten)       // Bounce-Buffer in Zeilen: 0 = aus, 10/20/30/40 (Neustart)
  // Hardware
  bool relays = false;            // Variante mit Relais
  bool relayInvert = false;
  int8_t buzzerPin = -1;          // Summer an freiem GPIO, -1 = keiner
  bool buzzerPassive = true;      // passiv (Ton per PWM) oder aktiv (an/aus)
  bool clickSound = false;        // Ton beim Tippen
  // SD-Karte
  bool autoBackup = true;         // nach Änderungen automatisch auf die Karte sichern

  void load();
  void save();
  void toJson(JsonObject o, bool withSecrets = false) const;
  // übernimmt nur vorhandene Felder; liefert true wenn Netzwerk neu starten muss
  bool fromJson(JsonObjectConst o);
  bool displayRestartNeeded = false;   // Pixeltakt/Bounce geändert
  String effectiveHostname() const;
};

extern Settings settings;
String chipSuffix();   // letzte 3 Byte der MAC als Hex, z. B. "a1b2c3"
