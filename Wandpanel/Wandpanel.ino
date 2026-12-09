// ============================================================
//  Wandpanel – eigene Firmware für das GUITION ESP32-4848S040
//  LVGL 9 + Arduino_GFX, Web-UI mit Seiten-Designer,
//  Anbindung an ioBroker über den Adapter ioBroker.wandpanel
//  Board-Einstellungen: siehe config.h
// ============================================================
#include "config.h"
#include "Settings.h"
#include "Board.h"
#include "Layout.h"
#include "Values.h"
#include "Gui.h"
#include "Net.h"
#include "Web.h"
#include "Link.h"

void setup() {
  Serial.begin(115200);
  delay(50);
  Serial.printf("\n%s %s – Seriennummer %s\n", FW_NAME, FW_VERSION, chipSuffix().c_str());

  settings.load();
  Board::begin();
  Board::relaysBegin();
  Layout::begin();
  Gui::begin();

  // Relais als Werte bereitstellen (Kacheln mit state "relay:1" .. "relay:3")
  if (settings.relays)
    for (int i = 1; i <= RELAY_COUNT; i++) Values::set("relay:" + String(i), "false", false);

  Gui::rebuild();

  // Bedienung am Panel -> Relais oder ioBroker
  Gui::onSet([](const String &id, const String &val) {
    if (id.startsWith("relay:")) {
      int n = id.substring(6).toInt();
      if (n >= 1 && n <= RELAY_COUNT) Board::relaySet(n - 1, Values::isTrue(val));
    } else {
      Link::sendSet(id, val);
    }
  });
  Gui::onPage([](int p) { Link::sendPage(p); });
  Values::onChange([](const String &id, const String &val) { Link::sendValue(id, val); });

  Net::begin();
  Web::begin();
  Link::begin();
  Serial.printf("[mem] Heap frei %lu, PSRAM frei %lu\n", (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getFreePsram());
}

void loop() {
  static uint32_t lastStatus = 0;
  Net::loop();
  Web::loop();
  Link::loop();
  Gui::loop();
  if (millis() - lastStatus > 1000) {
    lastStatus = millis();
    Gui::setStatus(Net::connected(), Net::rssi(), Link::adapterConnected());
  }
  delay(2);
}
