#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Online-Update aus den GitHub-Releases (Lowtec192/ESP32-4848S040)
namespace Ota {
  void begin();
  void loop();                     // prüft einmal täglich, führt angeforderte Updates aus

  void requestCheck();             // Prüfung im nächsten loop()
  void requestInstall();           // Download + Installation im nächsten loop()
  void toJson(JsonObject o);       // Status für /api/status und /api/update/github

  bool busy();
  bool available();                // neuere Version auf GitHub
  String latestVersion();
  String releaseNotes();
  String lastError();
  int compareVersions(const String &a, const String &b);   // <0, 0, >0

  // Firmware über den ioBroker-Adapter (Store.h): er sucht auf GitHub und lädt; installiert wird per /api/update
  void offer(const String &version, size_t size, const String &notes);   // version leer = nichts Neueres
  void offerFailed(const String &msg);
  void uploadStarted();            // Abbild kommt gerade an

  // Passt dieses Abbild zu diesem Gerät? data = Anfang der Datei (mindestens IMAGE_HEAD Bytes).
  // Ein falsches Abbild würde das Display dunkel lassen; leerer Text = passt, sonst die Meldung.
  static const size_t IMAGE_HEAD = 320;
  String imageMismatch(const uint8_t *data, size_t len);

  // Update von der SD-Karte: <FW_FILE>-x.y.z.bin im Hauptordner der Karte oder in /wandpanel
  void sdScan();                   // Karte nach Firmware-Dateien durchsuchen
  void sdList(JsonArray a);        // gefundene Dateien mit Version
  bool sdAvailable();              // neuere Version auf der Karte
  String sdVersion();              // höchste Version auf der Karte
  String sdPath();
  void requestSdInstall(const String &path);   // im nächsten loop() installieren
}
