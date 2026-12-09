#pragma once
#include <Arduino.h>

// WebSocket-Verbindung (Port 81) zum ioBroker-Adapter und zur Web-Oberfläche
//
// Panel -> Client:
//   {"t":"info","device":"wandpanel","version":..,"name":..,"rev":..,"page":..,"ids":[..]}
//   {"t":"vals","v":{id:wert,...}}       alle bekannten Werte (nur an Web-UI)
//   {"t":"val","id":..,"val":..}         Wert geändert (nur an Web-UI)
//   {"t":"set","id":..,"val":..}         Bedienung am Panel -> ioBroker setzen
//   {"t":"ids","rev":..,"ids":[..]}      Layout geändert, neue ID-Liste
//   {"t":"page","page":n}
// Client -> Panel:
//   {"t":"hello","role":"adapter"|"ui","key":..}   key = API-Schlüssel bzw. UI-Token
//   {"t":"val","id":..,"val":..} / {"t":"vals","v":{..}}   Werte aus ioBroker
//   {"t":"set","id":..,"val":..}         (Web-UI) wie Bedienung am Panel
//   {"t":"page","page":n} {"t":"wake"} {"t":"toast","text":..}
namespace Link {
  void begin();
  void loop();
  void sendSet(const String &id, const String &val);
  void sendPage(int page);
  void sendIds();                 // nach Layout-Änderung
  void sendValue(const String &id, const String &val);   // an Web-UIs
  bool adapterConnected();
  uint8_t clientCount();
  uint32_t lastAdapterMsg();      // millis() der letzten Nachricht vom Adapter
  String uiToken();
}
