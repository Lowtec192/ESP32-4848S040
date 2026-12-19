// ============================================================
//  Wandpanel – eigene Firmware für das GUITION ESP32-4848S040
//  LVGL 9 + Arduino_GFX, Web-UI mit Seiten-Designer,
//  Anbindung an ioBroker über den Adapter ioBroker.esp32-4848s040
//  Board-Einstellungen: siehe config.h
// ============================================================
#include "config.h"
#include <esp_heap_caps.h>
#include "Settings.h"
#include "Board.h"
#include "Layout.h"
#include "Values.h"
#include "Gui.h"
#include "Picsum.h"
#include "Net.h"
#include "Web.h"
#include "Link.h"
#include "Ota.h"
#include "Sd.h"
#include "Backup.h"
#include "Store.h"
#include "Slides.h"
#include "Matrix.h"
#include "Boot.h"
#include <WiFi.h>

// LVGL, JSON und Webserver laufen alle in loop(): 8 kB Standard-Stack reichen nicht sicher
SET_LOOP_TASK_STACK_SIZE(24 * 1024);

// Startschritt ins Protokoll und (sobald das Display läuft) auf den Bildschirm
static bool gfxOk = false;
static int bootLine = 0;
static bool bootQuiet = false;   // Startanimation: Schritte nur auf der seriellen Konsole
static void bootStep(const char *txt) {
  Serial.printf("[boot] %s  (intern frei %u kB, groesster Block %u kB, PSRAM frei %u kB)\n", txt,
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10, heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >> 10,
                heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10);
  Serial.flush();
  if (!gfxOk || bootQuiet) return;
  Board::gfx->setTextColor(RGB565_WHITE, RGB565_BLACK);
  Board::gfx->setTextSize(2);
  Board::gfx->setCursor(20, 60 + bootLine * 26);
  Board::gfx->print(txt);
  bootLine++;
}

void setup() {
  // malloc() ab 256 Byte in den PSRAM (Standard: erst ab 4 kB). Der knappe interne RAM bleibt so für
  // WLAN, HTTPS (mbedTLS darf nur intern), Zeichenpuffer und den Matrix-Regen.
  heap_caps_malloc_extmem_enable(256);
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n%s %s – Seriennummer %s\n", FW_NAME, FW_VERSION, chipSuffix().c_str());
  Serial.printf("[boot] Flash %lu MB, PSRAM %lu kB frei, Heap %lu kB frei\n",
                (unsigned long)(ESP.getFlashChipSize() >> 20), (unsigned long)(ESP.getFreePsram() >> 10),
                (unsigned long)(ESP.getFreeHeap() >> 10));
  static const char *RR[] = {"unbekannt", "Einschalten", "extern", "Software", "Absturz", "Interrupt-WDT", "Task-WDT",
                             "WDT", "Tiefschlaf", "Unterspannung", "SDIO", "USB", "JTAG", "eFuse", "Netzteil", "CPU-Sperre"};
  int rr = esp_reset_reason();
  Serial.printf("[boot] Neustart-Grund: %s (%d)\n", (rr >= 0 && rr < 16) ? RR[rr] : "?", rr);
  if (!ESP.getPsramSize()) Serial.println("[boot] FEHLER: kein PSRAM erkannt – Board-Einstellung 'OPI PSRAM' prüfen");

  bootStep("Einstellungen laden");
  settings.load();
  // WLAN-Treiber zuerst starten: er braucht internen RAM, den sonst LVGL und Display belegen
  bootStep("WLAN-Treiber starten");
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  bootStep("Display starten");
  gfxOk = Board::begin();
  // nach Absturz oder Wächter-Neustart keine Animation: schnell wieder bedienbar, Startschritte sichtbar
  const bool crashed = rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT ||
                       rr == ESP_RST_CPU_LOCKUP;
  Board::setBacklight(settings.brightness);   // sofort Licht, nicht erst nach dem Start
  if (gfxOk && Boot::still(crashed)) {
    bootQuiet = true;
  } else if (gfxOk) {
    Board::gfx->setTextColor(0x7E08 /* grün */);
    Board::gfx->setTextSize(3);
    Board::gfx->setCursor(20, 20);
    Board::gfx->print(FW_NAME " " FW_VERSION);
    bootStep("Display OK");
  } else {
    bootStep("Display FEHLER");
  }
  Board::relaysBegin();
  Board::buzzerBegin();
  bootStep("SD-Karte");
  Sd::begin();
  Events::add("Start %s %s, Grund: %s", FW_NAME, FW_VERSION, (rr >= 0 && rr < 16) ? RR[rr] : "?");
  bootStep("Dateisystem (1. Start: formatieren...)");
  Layout::begin();
  bootStep("Oberflaeche starten");
  Gui::begin();

  // Relais als Werte bereitstellen (Kacheln mit state "relay:1" .. "relay:3")
  if (settings.relays)
    for (int i = 1; i <= RELAY_COUNT; i++) Values::set("relay:" + String(i), "false", false);

  bootStep("Seiten aufbauen");
  Gui::rebuild();

  // Bedienung am Panel -> Relais oder ioBroker
  Gui::onSet([](const String &id, const String &val) {
    if (id.startsWith("relay:")) {
      int n = id.substring(6).toInt();
      if (n >= 1 && n <= RELAY_COUNT) Board::relaySet(n - 1, Values::isTrue(val));
    } else {
      Link::sendSet(id, val);
    }
    Events::add("Bedienung: %s = %s", id.c_str(), val.c_str());
  });
  Gui::onPage([](int p) { Link::sendPage(p); });
  Gui::onPalm([]() { Link::sendPalm(); });

  // WLAN-Zugang aus /wifi.txt auf der SD-Karte oder im internen Speicher
  Backup::applyWifiTxt();
  Values::onChange([](const String &id, const String &val) { Link::sendValue(id, val); });

  bootStep("WLAN starten");
  Net::begin();
  Web::begin();
  Link::begin();
  Picsum::begin();
  if (!crashed) Boot::begin();
  Gui::offerRestore();   // neues Panel + Sicherung auf der Karte: Übernehmen anbieten
  Serial.printf("[boot] fertig, freier Stack loop: %u Bytes\n", uxTaskGetStackHighWaterMark(nullptr));
  Serial.printf("[mem] Heap frei %lu, PSRAM frei %lu\n", (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getFreePsram());
}

void loop() {
  static uint32_t lastStatus = 0;
  Net::loop();
  Web::loop();
  Link::loop();
  Store::loop();
  Slides::loop();
  Ota::loop();
  Sd::loop();
  Backup::loop();
  Board::loop();
  Matrix::loop();
  Picsum::loop();
  Gui::loop();
  Boot::loop();
  if (millis() - lastStatus > 1000) {
    lastStatus = millis();
    Gui::setStatus(Net::connected(), Net::rssi(), Link::adapterConnected());
  }
  delay(2);
}
