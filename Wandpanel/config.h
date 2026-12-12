#pragma once
// ============================================================
//  Wandpanel – Firmware für GUITION ESP32-4848S040
//  Board-Einstellungen in der Arduino IDE:
//    Board:            ESP32S3 Dev Module
//    Flash Size:       16MB (128Mb)
//    Flash Mode:       QIO 80MHz
//    PSRAM:            OPI PSRAM
//    Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
//    USB CDC On Boot:  Disabled   (Upload über CH340)
// ============================================================

#define FW_NAME     "Wandpanel"
#define FW_VERSION  "0.10.2"
#define DEVICE_TYPE "wandpanel"   // Kennung für mDNS und ioBroker-Adapter
#define GITHUB_REPO "Lowtec192/ESP32-4848S040"   // Quelle für das Online-Update

// ---------- Display (ST7701S, RGB-Parallel) ----------
#define SCREEN_W 480
#define SCREEN_H 480
#define PIN_BL       38
#define PIN_LCD_CS   39
#define PIN_LCD_SCK  48
#define PIN_LCD_MOSI 47
#define PIN_LCD_DE   18
#define PIN_LCD_VSYNC 17
#define PIN_LCD_HSYNC 16
#define PIN_LCD_PCLK 21

// ---------- Touch (GT911) ----------
#define PIN_TOUCH_SDA 19
#define PIN_TOUCH_SCL 45
#define TOUCH_ADDR    0x5D

// ---------- Relais (nur Variante mit Relais) ----------
#define RELAY_COUNT 3
static const int RELAY_PINS[RELAY_COUNT] = {40, 2, 1};

// ---------- Netzwerk ----------
#define HTTP_PORT 80
#define WS_PORT   81
#define AP_PREFIX "Wandpanel-"

// ---------- Dateien ----------
#define LAYOUT_FILE "/layout.json"
#define BG_FILE     "/bg.rgb565"
#define ICON_DIR    "/icons"
#define ICON_PX     40
#define BG_DIR      "/bg"          // weitere Hintergrundbilder (je Seite), <name>.rgb565

// ---------- SD-Karte (SPI, teilt SCK/MOSI mit der Display-Initialisierung) ----------
#define PIN_SD_CS   42
#define PIN_SD_MISO 41
#define PIN_SD_SCK  48
#define PIN_SD_MOSI 47
#define SD_DIR      "/wandpanel"               // eigener Ordner auf der Karte
#define SD_BACKUP   SD_DIR "/sicherung"
#define SD_SLIDES   SD_DIR "/diashow"
#define SD_HIST     SD_DIR "/verlauf"
#define SD_LOG      SD_DIR "/protokoll"
