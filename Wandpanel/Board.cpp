#include "Board.h"
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp32s3/rom/cache.h>
#include <esp_heap_caps.h>
#include "config.h"
#include "Settings.h"
#include <Wire.h>

namespace Board {

// ---------------- Display ----------------
#ifdef PIN_LCD_CS   // Display-Controller wird über SPI initialisiert
static Arduino_DataBus *bus = new Arduino_SWSPI(
    GFX_NOT_DEFINED /* DC */, PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_MOSI, GFX_NOT_DEFINED /* MISO */);
#endif

// ---------------- Bildausgabe ----------------
// Der RGB-Treiber läuft ohne eigenen Bildspeicher: Er verlangt die Zeilen streifenweise (Bounce-Buffer), und fill()
// liefert sie. Im Normalfall kommen sie aus dem Bildspeicher, beim Wischen direkt aus zwei Seitenbildern (Snap.h).
// Die Verschiebung wird nur am Bildanfang übernommen. Dadurch reißt das Bild nicht, und es muss nichts kopiert werden.
struct Slide {
  const uint16_t *a = nullptr, *b = nullptr;   // linke und rechte Seite, nullptr = leer
  int off = 0;                                 // so weit ist a nach links hinausgeschoben
  int y0 = 0;                                  // erste logische Zeile der Seitenbilder, darüber Bildspeicher
  uint16_t empty = 0;
  bool on = false, flip = false;               // flip: um 180 Grad gedreht
};
static Slide want[2], cur;                     // want: zuletzt gewünscht, want[wantIdx] gilt
static volatile uint8_t wantIdx = 0;
static volatile uint32_t latched = 0, moved = 0;   // Bildanfänge; davon mit anderer Verschiebung
static uint16_t *fbuf = nullptr;

// Interrupt: nur Code und Daten im internen RAM, deshalb einfache Schleifen und memcpy
static bool IRAM_ATTR fill(esp_lcd_panel_handle_t, void *dst, int pos, int len, void *) {
  uint16_t *out = (uint16_t *)dst;
  if (!pos) {
    const Slide &w = want[wantIdx];
    if (w.on && (!cur.on || w.off != cur.off || w.a != cur.a)) moved = moved + 1;
    cur = w;
    latched = latched + 1;
  }
  const int px = len / 2;
  if (!cur.on) {
    memcpy(out, fbuf + pos, len);
    int next = pos + px;
    if (next >= SCREEN_W * SCREEN_H) next = 0;
    Cache_Start_DCache_Preload((uint32_t)(fbuf + next), len, 0);
    return false;
  }
  for (int y = pos / SCREEN_W, end = (pos + px) / SCREEN_W; y < end; y++, out += SCREEN_W) {
    const int ly = (cur.flip ? SCREEN_H - 1 - y : y) - cur.y0;
    if (ly < 0) { memcpy(out, fbuf + y * SCREEN_W, SCREEN_W * 2); continue; }
    const int off = cur.off, na = SCREEN_W - off;
    const uint16_t *a = cur.a ? cur.a + ly * SCREEN_W + off : nullptr, *b = cur.b ? cur.b + ly * SCREEN_W : nullptr;
    if (!cur.flip) {
      if (a) memcpy(out, a, na * 2); else for (int x = 0; x < na; x++) out[x] = cur.empty;
      if (b) memcpy(out + na, b, off * 2); else for (int x = na; x < SCREEN_W; x++) out[x] = cur.empty;
    } else {
      uint16_t *o = out + SCREEN_W;
      for (int x = 0; x < na; x++) *--o = a ? a[x] : cur.empty;
      for (int x = 0; x < off; x++) *--o = b ? b[x] : cur.empty;
    }
  }
  return false;
}

// wie Arduino_RGB_Display, aber mit eigenem Bildspeicher und fill()
class Display : public Arduino_RGB_Display {
public:
  using Arduino_RGB_Display::Arduino_RGB_Display;
  esp_lcd_panel_handle_t panel = nullptr;

  bool begin(int32_t = GFX_NOT_DEFINED) override {
#ifdef PIN_LCD_CS
    if (!bus->begin()) return false;
    bus->sendCommand(0x01);        // Reset
    delay(120);
    bus->batchOperation((uint8_t *)st7701_type9_init_operations, sizeof(st7701_type9_init_operations));
#endif
    fbuf = (uint16_t *)heap_caps_aligned_calloc(64, 1, (size_t)SCREEN_W * SCREEN_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fbuf) return false;
    _framebuffer = fbuf;
    esp_lcd_rgb_panel_config_t c = {};
    const int pins[] = {LCD_PINS_B, LCD_PINS_G, LCD_PINS_R};   // je niederwertigstes Bit zuerst
    const int h[] = {LCD_HSYNC}, v[] = {LCD_VSYNC};            // Front-Porch, Impuls, Back-Porch
    c.clk_src = LCD_CLK_SRC_DEFAULT;
    c.timings.pclk_hz = (uint32_t)settings.pclkMHz * 1000000UL;
    c.timings.h_res = SCREEN_W;
    c.timings.v_res = SCREEN_H;
    c.timings.hsync_front_porch = h[0];
    c.timings.hsync_pulse_width = h[1];
    c.timings.hsync_back_porch = h[2];
    c.timings.vsync_front_porch = v[0];
    c.timings.vsync_pulse_width = v[1];
    c.timings.vsync_back_porch = v[2];
    c.timings.flags.pclk_active_neg = LCD_PCLK_NEG;
    c.data_width = 16;
#if ESP_ARDUINO_VERSION_MAJOR >= 4
    c.in_color_format = LCD_COLOR_FMT_RGB565;
#else
    c.bits_per_pixel = 16;
#endif
    c.dma_burst_size = 64;
    c.bounce_buffer_size_px = (size_t)SCREEN_W * settings.bounceLines;
    c.hsync_gpio_num = (gpio_num_t)PIN_LCD_HSYNC;
    c.vsync_gpio_num = (gpio_num_t)PIN_LCD_VSYNC;
    c.de_gpio_num = (gpio_num_t)PIN_LCD_DE;
    c.pclk_gpio_num = (gpio_num_t)PIN_LCD_PCLK;
    c.disp_gpio_num = GPIO_NUM_NC;
    for (int i = 0; i < 16; i++) c.data_gpio_nums[i] = (gpio_num_t)pins[i];
    c.flags.disp_active_low = true;
    c.flags.no_fb = true;
    if (esp_lcd_new_rgb_panel(&c, &panel) != ESP_OK) return false;
    esp_lcd_rgb_panel_event_callbacks_t cb = {};
    cb.on_bounce_empty = fill;
    if (esp_lcd_rgb_panel_register_event_callbacks(panel, &cb, nullptr) != ESP_OK) return false;
    if (esp_lcd_panel_reset(panel) != ESP_OK || esp_lcd_panel_init(panel) != ESP_OK) return false;
    return true;
  }
};
static Display *display = nullptr;
Arduino_RGB_Display *gfx = nullptr;

// Panel erst in begin() anlegen, damit Pixeltakt und Bounce-Buffer aus den Einstellungen kommen
static void createPanel() {
  Serial.printf("[gfx] Pixeltakt %u MHz, Bounce-Buffer %u Zeilen\n", settings.pclkMHz, settings.bounceLines);
  gfx = display = new Display(SCREEN_W, SCREEN_H, nullptr, 0 /* rotation */, true /* auto_flush */);
}

static uint8_t rot = 0;

static void slideSet(const Slide &s) {
  const uint8_t i = 1 - wantIdx;
  want[i] = s;
  __sync_synchronize();
  wantIdx = i;
}

bool slide(const uint16_t *a, const uint16_t *b, int off, int y0, uint16_t empty) {
  if (rot & 1) return false;       // hochkant: spaltenweise lesen wäre zu langsam für den Interrupt
  Slide s;
  s.a = a;
  s.b = b;
  s.off = off;
  s.y0 = y0;
  s.empty = empty;
  s.on = true;
  s.flip = rot == 2;
  slideSet(s);
  return true;
}

void slideEnd() {
  if (!want[wantIdx].on) return;
  slideSet(Slide());
  // Die Seitenbilder sind erst frei, wenn ein neues Bild aus dem Bildspeicher begonnen hat
  const uint32_t n = latched;
  for (int i = 0; i < 60 && latched == n; i++) delay(1);
}

uint32_t slideFrames() { return moved; }

// Bildausgabe neu synchronisieren. Nötig nach Flash-Schreibzugriffen: Solange der Cache aus ist,
// kann der Bounce-Buffer nicht nachgeladen werden und das Bild verrutscht. Der Neustart greift im
// nächsten VSYNC.
void panelResync() {
  if (display && display->panel) esp_lcd_rgb_panel_restart(display->panel);
}

static uint8_t blPct = 0;
static bool blPwm = false;   // false = LEDC nicht verfügbar, Beleuchtung nur an/aus
static bool touchFound = false;
static const uint8_t BL_BITS = BL_PWM_BITS;
static const uint32_t BL_FULL = (1 << BL_BITS) - 1;
static float blCur = -1;            // aktuell ausgegebene Helligkeit in % (für das Überblenden)
static uint32_t blLastStep = 0;
static uint32_t blTestUntil = 0;    // Kalibrierung: Rohwert bis dann
static uint16_t blFreqNow = 0;

// Helligkeit in % -> Tastgrad. Quadratische Kennlinie, damit jeder Schritt am Regler ähnlich
// stark wirkt; dazwischen die gemessenen Grenzen des LED-Treibers (Einstellungen blMin/blMax).
static uint32_t dutyFor(float pct) {
  if (pct <= 0.05f) return 0;
  float f = constrain(pct, 0.0f, 100.0f) / 100.0f;
  float d = settings.blMin + (settings.blMax - settings.blMin) * f * f;
  return (uint32_t)lroundf(d * BL_FULL / 100.0f);
}

static void writeBl(float pct) {
  blCur = pct;
  if (!blPwm) {
    digitalWrite(PIN_BL, pct > 0 ? HIGH : LOW);
    return;
  }
  ledcWrite(PIN_BL, dutyFor(pct));
}

void backlightBegin() {
  uint16_t f = settings.blFreq;
  if (f == blFreqNow && blPwm) {   // nur Grenzen geändert
    if (blCur >= 0) writeBl(blCur);
    return;
  }
  if (blPwm) ledcDetach(PIN_BL);
  // eigener Kanal 0 (Timer 0); der Summer nutzt Kanal 2 mit eigenem Timer
  blPwm = ledcAttachChannel(PIN_BL, f, BL_BITS, 0);
  if (!blPwm) {
    Serial.println("[bl] LEDC nicht verfügbar, Beleuchtung nur an/aus");
    pinMode(PIN_BL, OUTPUT);
  }
  blFreqNow = f;
  Serial.printf("[bl] PWM %u Hz, Tastgrad %u..%u %%\n", f, settings.blMin, settings.blMax);
  if (blCur >= 0) writeBl(blCur);
}

void backlightTest(float dutyPct, uint16_t freq) {
  if (!blPwm) return;
  if (freq && freq != blFreqNow) {
    ledcChangeFrequency(PIN_BL, freq, BL_BITS);
    blFreqNow = freq;
  }
  blTestUntil = millis() + 5000;
  ledcWrite(PIN_BL, (uint32_t)lroundf(constrain(dutyPct, 0.0f, 100.0f) * BL_FULL / 100.0f));
}

void setBacklight(uint8_t pct) {
  if (pct > 100) pct = 100;
  if (pct != blPct) Serial.printf("[bl] %u %%\n", pct);
  blPct = pct;
  if (blTestUntil) return;                       // Kalibrierung läuft, danach übernimmt loop()
  if (!settings.blFade || blCur < 0) writeBl(pct);   // sonst blendet loop() über
}

static void backlightLoop() {
  uint32_t now = millis();
  if (blTestUntil) {
    if ((int32_t)(now - blTestUntil) < 0) return;
    blTestUntil = 0;
    if (blFreqNow != settings.blFreq) { blFreqNow = 0; backlightBegin(); }
    writeBl(blPct);
    return;
  }
  if (blCur == blPct || now - blLastStep < 10) return;
  float dt = (now - blLastStep) / 1000.0f;
  blLastStep = now;
  if (dt > 0.1f) dt = 0.01f;
  // ganzer Bereich in ca. 0,5 s, kleine Änderungen entsprechend schneller
  float step = 200.0f * dt;
  float diff = blPct - blCur;
  writeBl(fabsf(diff) <= step ? blPct : blCur + (diff > 0 ? step : -step));
}

uint8_t backlight() { return blPct; }

void setRotation(uint8_t r) {
  rot = r & 3;
  gfx->setRotation(rot);
}

// ---------------- Touch GT911 ----------------
static bool gtRead(uint16_t reg, uint8_t *buf, uint8_t len) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)TOUCH_ADDR, len) != len) return false;
  for (uint8_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

static void gtWrite(uint16_t reg, uint8_t val) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  Wire.write(val);
  Wire.endTransmission();
}

static uint16_t gtMaxX = SCREEN_W, gtMaxY = SCREEN_H;

static void touchBegin() {
#ifdef PIN_TOUCH_RST
  // Reset; INT währenddessen auf LOW wählt die Adresse 0x5D
  pinMode(PIN_TOUCH_INT, OUTPUT);
  pinMode(PIN_TOUCH_RST, OUTPUT);
  digitalWrite(PIN_TOUCH_INT, LOW);
  digitalWrite(PIN_TOUCH_RST, LOW);
  delay(20);
  digitalWrite(PIN_TOUCH_RST, HIGH);
  delay(60);
  pinMode(PIN_TOUCH_INT, INPUT);
  delay(50);
#endif
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, 400000);
  uint8_t id[4] = {0};
  touchFound = gtRead(0x8140, id, 4);
  if (touchFound) {
    uint8_t res[4];
    if (gtRead(0x8048, res, 4)) {   // im Chip hinterlegte Auflösung
      uint16_t mx = res[0] | (res[1] << 8), my = res[2] | (res[3] << 8);
      if (mx > 100 && mx < 2000) gtMaxX = mx;
      if (my > 100 && my < 2000) gtMaxY = my;
    }
    Serial.printf("[touch] GT%c%c%c%c gefunden, %ux%u\n", id[0], id[1], id[2], id[3], gtMaxX, gtMaxY);
  } else {
    Serial.println("[touch] GT911 nicht gefunden");
  }
}

bool touchOk() { return touchFound; }

static TouchInfo ti;
const TouchInfo &touchInfo() { return ti; }

static void mapPoint(int32_t px, int32_t py, int16_t &ox, int16_t &oy) {
  px = px * SCREEN_W / gtMaxX;
  py = py * SCREEN_H / gtMaxY;
  if (px >= SCREEN_W) px = SCREEN_W - 1;
  if (py >= SCREEN_H) py = SCREEN_H - 1;
  // physische Koordinaten -> logische (passend zu Arduino_GFX-Drehung)
  switch (rot) {
    case 1: ox = py; oy = SCREEN_W - 1 - px; break;
    case 2: ox = SCREEN_W - 1 - px; oy = SCREEN_H - 1 - py; break;
    case 3: ox = SCREEN_H - 1 - py; oy = px; break;
    default: ox = px; oy = py;
  }
}

bool touchRead(int16_t &x, int16_t &y) {
  static bool lastDown = false;
  static int16_t lx = 0, ly = 0;
  if (!touchFound) return false;
  uint8_t st;
  if (!gtRead(0x814E, &st, 1)) return lastDown;
  if (!(st & 0x80)) {               // keine neuen Daten: letzten Zustand halten
    x = lx; y = ly;
    return lastDown;
  }
  uint8_t n = st & 0x0F;
  bool down = false;
  ti.large = st & 0x40;
  ti.n = 0;
  ti.maxSize = 0;
  if (n > 0 && n <= 5) {
    uint8_t p[40];
    if (gtRead(0x814F, p, 8 * n)) {
      for (uint8_t i = 0; i < n; i++) {
        const uint8_t *q = p + 8 * i;
        mapPoint(q[1] | (q[2] << 8), q[3] | (q[4] << 8), ti.x[i], ti.y[i]);
        ti.size[i] = q[5] | (q[6] << 8);
        if (ti.size[i] > ti.maxSize) ti.maxSize = ti.size[i];
      }
      ti.n = n;
      lx = ti.x[0];
      ly = ti.y[0];
      down = true;
    }
  }
  gtWrite(0x814E, 0);
  lastDown = down;
  x = lx; y = ly;
  return down;
}

// ---------------- Start ----------------
bool begin() {
#ifdef PIN_LCD_RST
  pinMode(PIN_LCD_RST, OUTPUT);
  digitalWrite(PIN_LCD_RST, LOW);
  delay(100);
  digitalWrite(PIN_LCD_RST, HIGH);
  delay(100);
#endif
  // PWM-Frequenz und nutzbarer Bereich kommen aus den Einstellungen (Vorgaben im Geräteprofil)
  backlightBegin();
  blPct = 100;
  writeBl(100);   // während des Starts volle Helligkeit
  createPanel();
  // Auf Kern 0 starten: Dort landet dann auch der Interrupt, der den Bounce-Buffer laufend aus dem PSRAM füllt
  // (Panda Touch: gut 30 MB/s). Auf Kern 1 nähme er der Oberfläche einen großen Teil der Rechenzeit weg.
  static volatile int8_t started = -1;
  auto startFn = [](void *) { started = gfx->begin() ? 1 : 0; vTaskDelete(nullptr); };
  if (xTaskCreatePinnedToCore(startFn, "display", 6144, nullptr, 5, nullptr, 0) != pdPASS) started = gfx->begin() ? 1 : 0;
  while (started < 0) delay(5);
  if (!started) {
    Serial.println("[gfx] begin fehlgeschlagen");
    return false;
  }
  setRotation(settings.rotation);
  gfx->fillScreen(RGB565_BLACK);
  touchBegin();
  return true;
}

// ---------------- Summer ----------------
static int8_t bzPin = -1;
static bool bzPassive = true;
static uint32_t bzOff = 0;

void buzzerBegin() {
  if (bzPin >= 0) {
    if (bzPassive) ledcDetach(bzPin);
    pinMode(bzPin, INPUT);
  }
  bzPin = -1;
  if (!HAS_BUZZER || settings.buzzerPin < 0) return;
  // nicht zusammen mit den Relais betreiben: dieselben Pins
  if (settings.relays) return;
  bzPin = settings.buzzerPin;
  bzPassive = settings.buzzerPassive;
  if (bzPassive) {
    ledcAttachChannel(bzPin, 4000, 8, 2);
    ledcWrite(bzPin, 0);
  } else {
    pinMode(bzPin, OUTPUT);
    digitalWrite(bzPin, LOW);
  }
}

void beep(uint16_t freq, uint16_t ms) {
  if (bzPin < 0) return;
  if (bzPassive) ledcWriteTone(bzPin, freq);
  else digitalWrite(bzPin, HIGH);
  bzOff = millis() + ms;
  if (!bzOff) bzOff = 1;
}

void loop() {
  backlightLoop();
  if (bzOff && (int32_t)(millis() - bzOff) >= 0) {
    bzOff = 0;
    if (bzPin >= 0) {
      if (bzPassive) ledcWriteTone(bzPin, 0);
      else digitalWrite(bzPin, LOW);
    }
  }
}

// ---------------- Relais ----------------
#if HAS_RELAYS
static bool relayState[RELAY_COUNT] = {false};

void relaysBegin() {
  if (!settings.relays) return;
  for (int i = 0; i < RELAY_COUNT; i++) {
    pinMode(RELAY_PINS[i], OUTPUT);
    digitalWrite(RELAY_PINS[i], settings.relayInvert ? HIGH : LOW);
  }
}

void relaySet(uint8_t i, bool on) {
  if (!settings.relays || i >= RELAY_COUNT) return;
  relayState[i] = on;
  digitalWrite(RELAY_PINS[i], (on ^ settings.relayInvert) ? HIGH : LOW);
}

bool relayGet(uint8_t i) { return i < RELAY_COUNT && relayState[i]; }
#else
void relaysBegin() {}
void relaySet(uint8_t, bool) {}
bool relayGet(uint8_t) { return false; }
#endif

// ---------------- Screenshot ----------------
// BMP mit BI_BITFIELDS (RGB565), Zeilen von unten nach oben
static const uint32_t BMP_HDR = 14 + 40 + 12;

size_t screenshotSize() { return BMP_HDR + (size_t)SCREEN_W * SCREEN_H * 2; }

static void put16(uint8_t *b, uint16_t v) { b[0] = v; b[1] = v >> 8; }
static void put32(uint8_t *b, uint32_t v) { b[0] = v; b[1] = v >> 8; b[2] = v >> 16; b[3] = v >> 24; }

void screenshotWrite(Print &out) {
  uint8_t h[BMP_HDR] = {0};
  h[0] = 'B'; h[1] = 'M';
  put32(h + 2, screenshotSize());
  put32(h + 10, BMP_HDR);
  put32(h + 14, 40);
  put32(h + 18, SCREEN_W);
  put32(h + 22, SCREEN_H);
  put16(h + 26, 1);
  put16(h + 28, 16);
  put32(h + 30, 3);                 // BI_BITFIELDS
  put32(h + 34, SCREEN_W * SCREEN_H * 2);
  put32(h + 54, 0xF800);
  put32(h + 58, 0x07E0);
  put32(h + 62, 0x001F);
  out.write(h, BMP_HDR);

  uint16_t *fb = gfx->getFramebuffer();
  uint16_t *line = (uint16_t *)malloc(SCREEN_W * 2);
  if (!fb || !line) { free(line); return; }
  for (int ly = SCREEN_H - 1; ly >= 0; ly--) {
    for (int lx = 0; lx < SCREEN_W; lx++) {
      int px, py;   // logisch -> physisch (Gegenstück zu touchRead)
      switch (rot) {
        case 1: px = SCREEN_W - 1 - ly; py = lx; break;
        case 2: px = SCREEN_W - 1 - lx; py = SCREEN_H - 1 - ly; break;
        case 3: px = ly; py = SCREEN_H - 1 - lx; break;
        default: px = lx; py = ly;
      }
      line[lx] = fb[py * SCREEN_W + px];
    }
    out.write((uint8_t *)line, SCREEN_W * 2);
  }
  free(line);
}

void readRows(int y0, int h, uint16_t *out) {
  const uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  if (rot == 0) { memcpy(out, fb + (size_t)y0 * SCREEN_W, (size_t)h * SCREEN_W * 2); return; }
  for (int y = y0; y < y0 + h; y++, out += SCREEN_W) {
    if (rot == 2) {
      const uint16_t *p = fb + (size_t)(SCREEN_H - y) * SCREEN_W - 1;
      for (int x = 0; x < SCREEN_W; x++) out[x] = *p--;
    } else if (rot == 1) {
      for (int x = 0; x < SCREEN_W; x++) out[x] = fb[(size_t)x * SCREEN_W + SCREEN_W - 1 - y];
    } else {
      for (int x = 0; x < SCREEN_W; x++) out[x] = fb[(size_t)(SCREEN_H - 1 - x) * SCREEN_W + y];
    }
  }
}

void drawPair(const uint16_t *a, const uint16_t *b, int off, int y0, int h, uint16_t empty, uint16_t *strip, int stripH) {
  const int na = SCREEN_W - off;   // Breite des linken Teils
  auto row = [&](uint16_t *dst, int y) {
    if (a) memcpy(dst, a + (size_t)y * SCREEN_W + off, na * 2);
    else std::fill(dst, dst + na, empty);
    if (b) memcpy(dst + na, b + (size_t)y * SCREEN_W, off * 2);
    else std::fill(dst + na, dst + SCREEN_W, empty);
  };
  for (int y = 0; y < h; y += stripH) {   // über den Streifenpuffer, das Drehen macht Arduino_GFX
    const int n = min(stripH, h - y);
    for (int i = 0; i < n; i++) row(strip + (size_t)i * SCREEN_W, y + i);
    gfx->draw16bitRGBBitmap(0, y0 + y, strip, SCREEN_W, n);
  }
}

// Block (bx, by) in logischen Koordinaten lesen (Größe blk x blk, Drehung berücksichtigt)
void screenBlock(int bx, int by, int blk, uint16_t *out) {
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  int x0 = bx * blk, y0 = by * blk;
  if (rot == 0) {
    for (int y = 0; y < blk; y++) memcpy(out + y * blk, fb + (y0 + y) * SCREEN_W + x0, blk * 2);
    return;
  }
  for (int y = 0; y < blk; y++)
    for (int x = 0; x < blk; x++) {
      int lx = x0 + x, ly = y0 + y, px, py;
      switch (rot) {
        case 1: px = SCREEN_W - 1 - ly; py = lx; break;
        case 2: px = SCREEN_W - 1 - lx; py = SCREEN_H - 1 - ly; break;
        default: px = ly; py = SCREEN_H - 1 - lx; break;
      }
      out[y * blk + x] = fb[py * SCREEN_W + px];
    }
}

}  // namespace Board
