// JPEG-Dekodierung mit stb_image (public domain, https://github.com/nothings/stb) –
// kann im Gegensatz zu TJpgDec auch progressive JPEGs, wie sie picsum.photos liefert.
// Alle Puffer liegen im PSRAM (bei 480 x 480 zusammen etwa 2 MB, nur während des Dekodierens).
#include <Arduino.h>
#include <esp_heap_caps.h>

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_MALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM)
#define STBI_REALLOC(p, sz) heap_caps_realloc((p), (sz), MALLOC_CAP_SPIRAM)
#define STBI_FREE(p) heap_caps_free(p)
#define STBI_ASSERT(x) ((void)0)
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb_image.h"
#pragma GCC diagnostic pop

// RGB888 (3 Byte je Pixel) oder nullptr; freigeben mit stbJpegFree
uint8_t *stbJpegDecode(const uint8_t *data, size_t len, int *w, int *h, const char **err) {
  int n = 0;
  uint8_t *p = stbi_load_from_memory(data, (int)len, w, h, &n, 3);
  if (!p && err) *err = stbi_failure_reason();
  return p;
}

void stbJpegFree(uint8_t *p) { stbi_image_free(p); }

bool stbJpegInfo(const uint8_t *data, size_t len, int *w, int *h) {
  int n = 0;
  return stbi_info_from_memory(data, (int)len, w, h, &n) != 0;
}
