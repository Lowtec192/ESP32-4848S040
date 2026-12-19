#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"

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
  String alarmPin;                // Standard-PIN der Kacheln „Alarmanlage“, leer = keine
  String alarmPins = "{}";        // eigene PINs je Zustand: {"Kennung":"1234"}, siehe AlarmPins.h
  bool pinDots = false;           // eingegebene Stellen am Tastenfeld als Punkte zeigen
  // Anzeige
  uint8_t brightness = 80;        // 5..100 %
  uint8_t dimBrightness = 15;     // 0..100 % (0 = aus)
  uint16_t dimAfter = 60;         // s, 0 = nie
  uint16_t offAfter = 0;          // s, 0 = nie
  uint16_t homeAfter = 120;       // s bis zurück zur ersten Seite, 0 = nie
  uint8_t rotation = 0;           // 0..3 (je 90°), nicht quadratische Displays nur 0 und 2
  bool decimalComma = true;
  uint8_t pclkMHz = PCLK_DEF;     // Pixeltakt in MHz (Neustart), Grenzen im Geräteprofil
  uint8_t bounceLines = BOUNCE_DEF;   // Bounce-Buffer in Zeilen: 0 = aus, 10/20/30/40 (Neustart)
  // Hintergrundbeleuchtung
  uint16_t blFreq = BL_FREQ_DEF;  // PWM in Hz
  uint8_t blMin = 0;              // Tastgrad in %, ab dem es sichtbar leuchtet (1 % Helligkeit)
  uint8_t blMax = 100;            // Tastgrad in % für 100 % Helligkeit
  bool blFade = true;             // weich überblenden
  // Patsch-Geste (flache Hand auf dem Display)
  String palmAction;              // "" aus, off, clean, home, page, actions
  uint8_t palmPage = 1;           // für "page" (1 = erste Seite)
  String palmActions;             // für "actions": id=wert je Zeile
  uint8_t palmPoints = 3;         // ab so vielen Berührungspunkten (Hand = bis zu 5 kleine Punkte)
  uint16_t palmSize = 0;          // oder ab dieser Kontaktfläche (0 = nicht auswerten)
  // Matrix-Regen (docs/matrix-sync.md)
  bool mxEnabled = true;          // Start/Stopp von anderen Geräten annehmen
  bool mxBroadcast = false;       // Broadcast statt Multicast senden
  String mxNet;                   // Netzname, leer = nur Pakete ohne Netznamen
  String mxGroup;                 // eigene Gruppe, leer = nur "alle" (*)
  uint16_t mxDur = 60;            // Vorgaben für Start am Panel: Dauer in s (0 = bis Stopp)
  uint16_t mxSpeed = 100;         // Tempo 25..400 %
  uint8_t mxDensity = 60;         // Dichte 1..100 %
  String mxColor = "#00ff41";
  String mxText;                  // höchstens 32 Byte
  uint8_t mxSize = 1;             // Zeichengröße: 0 = 16x20, 1 = 12x15, 2 = 10x12
  // Hardware
  bool relays = false;            // Variante mit Relais
  bool relayInvert = false;
  int8_t buzzerPin = -1;          // Summer an freiem GPIO, -1 = keiner
  bool buzzerPassive = true;      // passiv (Ton per PWM) oder aktiv (an/aus)
  bool clickSound = false;        // Ton beim Tippen
  // Web-Oberfläche: zufälliges Hintergrundbild von picsum.photos (lädt der Browser, nicht das Panel)
  bool uiBg = false;
  uint16_t uiChange = 60;         // neues Bild: 0 = bei jedem Aufruf, 60 = stündlich, 1440 = täglich
  uint8_t uiBlur = 0;             // Unschärfe 0 = aus, 1..10 (picsum ?blur=)
  bool uiGray = false;            // schwarz-weiß
  uint8_t uiTrans = 30;           // Transparenz 0..100 %: wie stark Bild und Karten durchscheinen
  String uiPin;                   // festes Bild (picsum-Seed), leer = wechselt
  // Panel-Hintergrund von picsum.photos (lädt das Panel selbst, siehe Picsum.cpp)
  bool pxOn = false;
  uint16_t pxChange = 60;         // neues Bild nach Minuten, 0 = nur auf Knopfdruck
  uint8_t pxBlur = 0;             // Unschärfe 0..10
  bool pxGray = false;            // schwarz-weiß
  uint8_t pxDark = 30;            // abdunkeln 0..80 %
  bool wifiFile = false;          // WLAN-Zugang zusätzlich in /wifi.txt im internen Speicher (Klartext)
  // SD-Karte
  bool autoBackup = true;         // nach Änderungen automatisch auf die Karte sichern

  void load();
  void save();
  void applyBoardLimits();        // Einstellungen auf das beschränken, was das Gerät kann
  void toJson(JsonObject o, bool withSecrets = false) const;
  // übernimmt nur vorhandene Felder; liefert true wenn Netzwerk neu starten muss
  bool fromJson(JsonObjectConst o);
  bool displayRestartNeeded = false;   // Pixeltakt/Bounce geändert
  String effectiveHostname() const;
};

extern Settings settings;
String chipSuffix();   // letzte 3 Byte der MAC als Hex, z. B. "a1b2c3"
