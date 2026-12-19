#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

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
// Speicher im Adapter (Store.h, ab 0.19.0), info trägt dazu "store":1, "fresh":bool (noch kein eigenes Layout), "fw":Dateiname
// Panel -> Adapter:
//   {"t":"histq","req","id","h":Stunden,"n":Punkte}   {"t":"slideq","w","h","shuffle"}   {"t":"bak"}
//   {"t":"bakrestore","id"}   {"t":"ev","list":[{"t":ms,"m":Text}]}   {"t":"fwq"}   {"t":"fwcheck"}
//   {"t":"imgq","n","id","w","h","fit","tag"}   Bild für eine Kachel, siehe GuiImage.cpp (ab 0.25.0)
//   {"t":"iobq","to":n,"req","cmd",..}   Anfrage aus der Web-Oberfläche; Antwort {"t":"iobr","to":n,..} wie objr
// Adapter -> Panel:
//   {"t":"store","hist","bak","last":ms,"slides":n,"img":bool,"fw":{"version","size","notes"}|null,"fwOk"}
//   {"t":"hist","req","id","v":[..]}   {"t":"slide","none"|"error"} (das Bild selbst kommt per POST /api/slide)
//   {"t":"img","n","none"|"same"|"error"} (das Bild selbst kommt per POST /api/tileimg)   {"t":"img","id","new":true}
//   {"t":"bakoffer","id","name","ts","same"}   {"t":"progress","text","pct"}   {"t":"fwerr","msg"}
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
  bool toAdapter(JsonDocument &d);      // an den (ersten) verbundenen Adapter
  uint8_t clientCount();
  uint32_t lastAdapterMsg();      // millis() der letzten Nachricht vom Adapter
  String uiToken();
}
