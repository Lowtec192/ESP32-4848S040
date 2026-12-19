// Hintergrundbild und eigene Icons aus dem Dateisystem (FFat) laden und im PSRAM halten.
// Die Umrechnung (Skalieren, Farbformat) übernimmt der Browser beim Hochladen:
//   /bg.rgb565          Bildschirmgröße, RGB565 little endian (480 x 480: 460800 Bytes)
//   /icons/<name>.a8    40 x 40, 8 Bit Alpha (1600 Bytes), wird wie ein Schrift-Icon eingefärbt
#include "GuiInternal.h"
#include "config.h"
#include <FFat.h>
#include <map>
#include "Picsum.h"
#include "Snap.h"

namespace Gui {
namespace Assets {

static lv_image_dsc_t bgDsc;
static uint8_t *bgData = nullptr;
static bool bgTried = false;
static std::map<String, lv_image_dsc_t *> iconCache;
static std::map<String, lv_image_dsc_t *> pageBgCache;
static String pageBgShown;   // zuletzt geliefertes Seitenbild, wird noch angezeigt

static const size_t FULL = (size_t)SCREEN_W * SCREEN_H * 2;
// so viel PSRAM soll frei bleiben: Dekodieren eines picsum-Bildes (StbJpeg.h) plus Luft für die Oberfläche
static const size_t KEEP_FREE = (size_t)SCREEN_W * SCREEN_H * 9 / 2 + 300 * 1024;

static uint8_t *loadFile(const char *path, size_t expect) {
  if (!FFat.exists(path)) return nullptr;
  File f = FFat.open(path);
  if (!f || f.size() != expect) { f.close(); return nullptr; }
  uint8_t *buf = (uint8_t *)heap_caps_malloc(expect, MALLOC_CAP_SPIRAM);
  if (buf && f.read(buf, expect) != expect) { heap_caps_free(buf); buf = nullptr; }
  f.close();
  return buf;
}

const lv_image_dsc_t *background() {
  if (const lv_image_dsc_t *p = Picsum::image()) return p;   // picsum.photos an und Bild da
  if (!bgTried) {
    bgTried = true;
    bgData = loadFile(BG_FILE, SCREEN_W * SCREEN_H * 2);
    if (bgData) {
      memset(&bgDsc, 0, sizeof(bgDsc));
      bgDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
      bgDsc.header.cf = LV_COLOR_FORMAT_RGB565;
      bgDsc.header.w = SCREEN_W;
      bgDsc.header.h = SCREEN_H;
      bgDsc.header.stride = SCREEN_W * 2;
      bgDsc.data = bgData;
      bgDsc.data_size = SCREEN_W * SCREEN_H * 2;
    }
  }
  return bgData ? &bgDsc : nullptr;
}

const lv_image_dsc_t *icon(const char *name) {
  if (!name || strncmp(name, "u:", 2) != 0) return nullptr;
  String key = name + 2;
  auto it = iconCache.find(key);
  if (it != iconCache.end()) return it->second;
  String path = String(ICON_DIR "/") + key + ".a8";
  uint8_t *data = loadFile(path.c_str(), ICON_PX * ICON_PX);
  lv_image_dsc_t *d = nullptr;
  if (data) {
    d = (lv_image_dsc_t *)heap_caps_calloc(1, sizeof(lv_image_dsc_t), MALLOC_CAP_SPIRAM);
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_A8;
    d->header.w = ICON_PX;
    d->header.h = ICON_PX;
    d->header.stride = ICON_PX;
    d->data = data;
    d->data_size = ICON_PX * ICON_PX;
  }
  iconCache[key] = d;   // auch "nicht gefunden" merken
  return d;
}

static String pageBgPath(const char *name) { return String(BG_DIR "/") + name + ".rgb565"; }

bool hasPageBackground(const char *name) { return name && *name && FFat.exists(pageBgPath(name)); }

// weitere Hintergrundbilder für einzelne Seiten: /bg/<name>.rgb565
// Je Bild 450 bzw. 750 kB: nur so viele behalten, wie bequem in den PSRAM passen, den Rest bei Bedarf neu laden
const lv_image_dsc_t *pageBackground(const char *name) {
  if (!name || !*name) return nullptr;
  String key = name;
  auto it = pageBgCache.find(key);
  if (it != pageBgCache.end()) { pageBgShown = key; return it->second; }
  for (auto k = pageBgCache.begin(); k != pageBgCache.end() && ESP.getFreePsram() < KEEP_FREE + FULL;) {
    if (!k->second || k->first == pageBgShown) { ++k; continue; }
    heap_caps_free((void *)k->second->data);
    heap_caps_free(k->second);
    k = pageBgCache.erase(k);
  }
  pageBgShown = key;
  if (ESP.getFreePsram() <= FULL + 600 * 1024) Snap::release();   // die Seitenbilder sind entbehrlich
  uint8_t *data = ESP.getFreePsram() > FULL + 600 * 1024 ? loadFile(pageBgPath(name).c_str(), FULL) : nullptr;
  lv_image_dsc_t *d = nullptr;
  if (data) {
    d = (lv_image_dsc_t *)heap_caps_calloc(1, sizeof(lv_image_dsc_t), MALLOC_CAP_SPIRAM);
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_RGB565;
    d->header.w = SCREEN_W;
    d->header.h = SCREEN_H;
    d->header.stride = SCREEN_W * 2;
    d->data = data;
    d->data_size = SCREEN_W * SCREEN_H * 2;
  }
  if (d) pageBgCache[key] = d;   // fehlte nur der Platz, klappt es vielleicht beim nächsten Mal
  return d;
}

bool pageBackgroundRows(const char *name, int y, int h, uint16_t *out) {
  auto it = pageBgCache.find(name);
  const size_t pos = (size_t)y * SCREEN_W * 2, len = (size_t)h * SCREEN_W * 2;
  if (it != pageBgCache.end() && it->second) { memcpy(out, it->second->data + pos, len); return true; }
  File f = FFat.open(pageBgPath(name));
  bool ok = f && f.size() == FULL && f.seek(pos) && f.read((uint8_t *)out, len) == len;
  f.close();
  return ok;
}

// Nur zusammen mit Gui::rebuild() aufrufen: Zwischen Freigeben und Neuaufbau wird nicht gezeichnet,
// die alte Oberfläche verweist also nie auf bereits freigegebene Bilder.
void invalidate() {
  for (auto &kv : iconCache)
    if (kv.second) {
      heap_caps_free((void *)kv.second->data);
      heap_caps_free(kv.second);
    }
  iconCache.clear();
  for (auto &kv : pageBgCache)
    if (kv.second) {
      heap_caps_free((void *)kv.second->data);
      heap_caps_free(kv.second);
    }
  pageBgCache.clear();
  pageBgShown = "";
  if (bgData) {
    heap_caps_free(bgData);
  }
  bgData = nullptr;
  bgTried = false;
}

}  // namespace Assets
}  // namespace Gui
