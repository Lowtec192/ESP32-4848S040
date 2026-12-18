#pragma once
// Geräteprofil: GUITION ESP32-4848S040 (4", 480 x 480, ST7701S)
#define BOARD_ID    "4848s040"                 // Kennung im Abbild, in /api/status und für den Adapter
#define BOARD_NAME  "GUITION ESP32-4848S040"
#define FW_FILE     "Wandpanel"                // Firmware-Dateien: <FW_FILE>-x.y.z.bin

// ---------- Display (ST7701S, RGB-Parallel, Initialisierung per SPI) ----------
#define SCREEN_W 480
#define SCREEN_H 480
#define GRID_COLS_MAX 6                        // Spalten im Seitenraster (Zeilen immer bis 6)
#define PIN_BL       38
#define PIN_LCD_CS   39
#define PIN_LCD_SCK  48
#define PIN_LCD_MOSI 47
#define PIN_LCD_DE   18
#define PIN_LCD_VSYNC 17
#define PIN_LCD_HSYNC 16
#define PIN_LCD_PCLK 21
#define LCD_PINS_R   11, 12, 13, 14, 0
#define LCD_PINS_G   8, 20, 3, 46, 9, 10
#define LCD_PINS_B   4, 5, 6, 7, 15
#define LCD_HSYNC    10, 8, 50                 // Front-Porch, Impuls, Back-Porch
#define LCD_VSYNC    10, 8, 20
#define LCD_PCLK_NEG 0
#define PCLK_MIN     6                         // MHz
#define PCLK_MAX     16
#define PCLK_DEF     12
#define BOUNCE_DEF   30                        // Zeilen
#define BOUNCE_MAX   40

// ---------- Hintergrundbeleuchtung: der LED-Treiber verträgt nur niedrige PWM-Frequenzen ----------
#define BL_FREQ_DEF  500
#define BL_FREQ_MAX  20000
#define BL_PWM_BITS  12

// ---------- Touch (GT911) ----------
#define PIN_TOUCH_SDA 19
#define PIN_TOUCH_SCL 45
#define TOUCH_ADDR    0x5D

// ---------- Relais (nur Variante mit Relais), Summer an freiem Relais-Pin ----------
#define HAS_RELAYS  1
#define HAS_BUZZER  1
#define RELAY_COUNT 3
static const int RELAY_PINS[RELAY_COUNT] = {40, 2, 1};

// ---------- SD-Karte (SPI, teilt SCK/MOSI mit der Display-Initialisierung) ----------
#define HAS_SD      1
#define PIN_SD_CS   42
#define PIN_SD_MISO 41
#define PIN_SD_SCK  48
#define PIN_SD_MOSI 47
