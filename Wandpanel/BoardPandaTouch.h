#pragma once
// Geräteprofil: BigTreeTech Panda Touch (5", 800 x 480)
// Pins nach https://github.com/bigtreetech/PandaTouch_PlatformIO (docs/PINOUT.md), am Gerät geprüft.
#define BOARD_ID    "pandatouch"               // Kennung im Abbild, in /api/status und für den Adapter
#define BOARD_NAME  "BigTreeTech Panda Touch"
#define FW_FILE     "PandaTouch"               // Firmware-Dateien: <FW_FILE>-x.y.z.bin

// ---------- Display (RGB-Parallel, nur DE, keine Initialisierung nötig) ----------
#define SCREEN_W 800
#define SCREEN_H 480
#define GRID_COLS_MAX 8                        // Spalten im Seitenraster (Zeilen immer bis 6)
#define PIN_BL       21
#define PIN_LCD_RST  46
#define PIN_LCD_DE   38
#define PIN_LCD_VSYNC -1
#define PIN_LCD_HSYNC -1
#define PIN_LCD_PCLK 5
#define LCD_PINS_R   6, 7, 8, 9, 10
#define LCD_PINS_G   11, 12, 13, 14, 15, 16
#define LCD_PINS_B   17, 18, 48, 47, 39
#define LCD_HSYNC    8, 4, 8                   // Front-Porch, Impuls, Back-Porch
#define LCD_VSYNC    16, 4, 16
#define LCD_PCLK_NEG 1
#define PCLK_MIN     12                        // MHz
#define PCLK_MAX     23
#define PCLK_DEF     18                        // 15, 18 und 23 laufen am Gerät; BigTreeTech nimmt 14,8
#define BOUNCE_DEF   10                        // Zeilen (800 breit: 10 Zeilen belegen schon 32 kB intern)
#define BOUNCE_MAX   20

// ---------- Hintergrundbeleuchtung ----------
#define BL_FREQ_DEF  30000
#define BL_FREQ_MAX  30000
#define BL_PWM_BITS  10                        // der PWM-Takt (40 MHz) gibt bei 30 kHz nicht mehr her

// ---------- Touch (GT911), Adresse wird beim Reset über INT gewählt ----------
#define PIN_TOUCH_SDA 2
#define PIN_TOUCH_SCL 1
#define PIN_TOUCH_INT 40
#define PIN_TOUCH_RST 41
#define TOUCH_ADDR    0x5D

// ---------- nicht vorhanden ----------
// Achtung: Relais-, Summer- und SD-Pins des 4848S040 (1, 2, 40, 41, 42, 47, 48) sind hier mit
// Display und Touch belegt. Deshalb sind sie fest abgeschaltet, auch wenn eine Einstellung sie anfordert.
#define HAS_RELAYS  0
#define HAS_BUZZER  0
#define HAS_SD      0
#define RELAY_COUNT 3                          // Anzahl im Protokoll, es wird nichts geschaltet
