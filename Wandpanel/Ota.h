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
}
