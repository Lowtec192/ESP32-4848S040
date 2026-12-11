#pragma once
#include <Arduino.h>

// WebSocket-Verbindung (Port 81) zum ioBroker-Adapter und zur Web-Oberfläche
//
// Panel -> Client:
//   {"t":"info","device":"wandpanel","version":..,"name":..,"rev":..,"page":..,"ids":[..],"titles":[..]}
//   {"t":"palm"}                         flache Hand erkannt (ab 0.7.0)
//   {"t":"objq","to":n,"req":..,"q":..,"type":..,"write":..}   Datenpunkt-Suche aus dem Designer (ab 0.7.0)
// Adapter -> Panel (Antwort, wird an Web-UI-Client n weitergereicht):
//   {"t":"objr","to":n,"req":..,"list":[{"id","name","room","type","role","unit","min","max","write","val"}],"more":bool}
//   {"t":"st","page":..,"sleep":0-2,"brightness":..,"backlight":..,"sd":..,"update":"x.y.z","relays":[..]}
//                                        Zustand (nur an Adapter, bei jeder Änderung)
//   {"t":"vals","v":{id:wert,...}}       alle bekannten Werte (nur an Web-UI)
//   {"t":"val","id":..,"val":..}         Wert geändert (nur an Web-UI)
//   {"t":"set","id":..,"val":..}         Bedienung am Panel -> ioBroker setzen
//   {"t":"ids","rev":..,"ids":[..],"titles":[..]}   Layout geändert, neue ID-Liste
//   {"t":"page","page":n}
// Client -> Panel:
//   {"t":"hello","role":"adapter"|"ui","key":..}   key = API-Schlüssel bzw. UI-Token
//   {"t":"val","id":..,"val":..} / {"t":"vals","v":{..}}   Werte aus ioBroker
//   {"t":"set","id":..,"val":..}         (Web-UI) wie Bedienung am Panel
//   {"t":"page","page":n} {"t":"wake"} {"t":"toast","text":..,"ms":..}
//   {"t":"screen","on":false} {"t":"brightness","v":5-100} {"t":"relay","n":1-3,"on":true}
namespace Link {
  void begin();
  void loop();
  void sendSet(const String &id, const String &val);
  void sendPage(int page);
  void sendPalm();                     // flache Hand erkannt
  void sendIds();                 // nach Layout-Änderung
  void sendValue(const String &id, const String &val);   // an Web-UIs
  bool adapterConnected();
  uint8_t clientCount();
  uint32_t lastAdapterMsg();      // millis() der letzten Nachricht vom Adapter
  String uiToken();
}
