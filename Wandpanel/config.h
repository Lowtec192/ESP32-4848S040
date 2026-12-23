#pragma once
// ============================================================
//  Wandpanel – Firmware für GUITION ESP32-4848S040 und BigTreeTech Panda Touch
//  Board-Einstellungen in der Arduino IDE:
//    Board:            ESP32S3 Dev Module
//    Flash Size:       16MB (128Mb)
//    Flash Mode:       QIO 80MHz
//    PSRAM:            OPI PSRAM
//    Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
//    USB CDC On Boot:  Disabled   (Upload über CH340)
// ============================================================

#define FW_NAME     "Wandpanel"
#define FW_VERSION  "0.26.0"
#define DEVICE_TYPE "wandpanel"   // Kennung für mDNS und ioBroker-Adapter
#define GITHUB_REPO "Lowtec192/ESP32-4848S040"   // Quelle für das Online-Update

// ---------- Gerät ----------
// Vorgabe ist das 4848S040. Für das Panda Touch BOARD_PANDA_TOUCH setzen: in PlatformIO macht das
// "pio run -e pandatouch", in der Arduino IDE die nächste Zeile einkommentieren.
// #define BOARD_PANDA_TOUCH

#ifdef BOARD_PANDA_TOUCH
#include "BoardPandaTouch.h"
#else
#include "Board4848S040.h"
#endif

// ---------- Netzwerk ----------
#define HTTP_PORT 80
#define WS_PORT   81
#define AP_PREFIX "Wandpanel-"

// ---------- Dateien ----------
#define LAYOUT_FILE "/layout.json"
#define BG_FILE     "/bg.rgb565"
#define BOOT_IMG    "/boot.img"    // Bild der Startanimation, siehe Boot.cpp
#define ICON_DIR    "/icons"
#define ICON_PX     40
#define WIFI_FILE   "/wifi.txt"    // WLAN-Zugang im Klartext, siehe Backup::applyWifiTxt()
#define BG_DIR      "/bg"          // weitere Hintergrundbilder (je Seite), <name>.rgb565

// ---------- SD-Karte ----------
#define SD_DIR      "/wandpanel"               // eigener Ordner auf der Karte
#define SD_BACKUP   SD_DIR "/sicherung"
#define SD_SLIDES   SD_DIR "/diashow"
#define SD_HIST     SD_DIR "/verlauf"
#define SD_LOG      SD_DIR "/protokoll"
