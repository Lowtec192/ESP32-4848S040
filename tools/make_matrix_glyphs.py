#!/usr/bin/env python3
"""Zeichen für den Matrix-Regen als 4-Bit-Alphabitmaps (16 x 20) -> Wandpanel/MatrixGlyphs.h

Halbbreiten-Katakana wie im Film gespiegelt, dazu Ziffern und Zeichen für den Text (txt).
Schrift: Noto Sans JP (SIL OFL 1.1), Datei als Argument, z. B.
  curl -L -o NotoSansJP.ttf "https://raw.githubusercontent.com/google/fonts/main/ofl/notosansjp/NotoSansJP%5Bwght%5D.ttf"
  python3 tools/make_matrix_glyphs.py NotoSansJP.ttf
"""
import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageOps

CW, CH = 16, 20          # Zellgröße auf dem Panel
BOX_W, BOX_H = 14, 18    # Zeichen darin

KATAKANA = [chr(c) for c in range(0xFF66, 0xFF9E)]
RAIN_EXTRA = list("0123456789:.=*+-<>¦|Z")
TEXT = list("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyzÄÖÜäöüß!?,;'\"()/#&@%_")

_fonts = {}
def big(font_path, ch, weight=500):
    """Zeichen groß auf fester Grundlinie zeichnen (gleiche Lage für alle Zeichen)"""
    if font_path not in _fonts:
        font = ImageFont.truetype(font_path, 96)
        try:
            font.set_variation_by_axes([weight])
        except Exception:
            pass
        _fonts[font_path] = font
    img = Image.new("L", (160, 160), 0)
    ImageDraw.Draw(img).text((80, 120), ch, fill=255, font=_fonts[font_path], anchor="ms")
    return img

def group_box(font_path, chars):
    """gemeinsamer Ausschnitt einer Zeichengruppe -> einheitliche Größe und Grundlinie"""
    x0 = y0 = 999; x1 = y1 = 0
    for ch in chars:
        bb = big(font_path, ch).getbbox()
        if bb:
            x0, y0, x1, y1 = min(x0, bb[0]), min(y0, bb[1]), max(x1, bb[2]), max(y1, bb[3])
    # waagerecht symmetrisch um die Mitte (x = 80)
    half = max(80 - x0, x1 - 80)
    return (80 - half, y0, 80 + half, y1)

def render(font_path, ch, mirror, box):
    img = big(font_path, ch).crop(box)
    if mirror:
        img = ImageOps.mirror(img)
    s = min(BOX_W / img.width, BOX_H / img.height)
    w, h = max(1, round(img.width * s)), max(1, round(img.height * s))
    img = img.resize((w, h), Image.LANCZOS)
    out = Image.new("L", (CW, CH), 0)
    out.paste(img, ((CW - w) // 2, (CH - h) // 2))
    return out

def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    fp = sys.argv[1]
    # Katakana für sich, Ziffern/Zeichen/Text gemeinsam (gleiche Größe und Grundlinie)
    kbox = group_box(fp, KATAKANA)
    lbox = group_box(fp, RAIN_EXTRA + TEXT)
    chars = [(c, True, kbox) for c in KATAKANA] + [(c, False, lbox) for c in RAIN_EXTRA + TEXT]
    rain_count = len(KATAKANA) + len(RAIN_EXTRA)
    data = []
    for ch, mirror, box in chars:
        im = render(fp, ch, mirror, box)
        px = list(im.tobytes())
        packed = []
        for i in range(0, len(px), 2):
            a, b = px[i] >> 4, px[i + 1] >> 4
            packed.append((a << 4) | b)
        data.append(packed)
    root = os.path.join(os.path.dirname(__file__), "..", "Wandpanel")
    with open(os.path.join(root, "MatrixGlyphs.h"), "w", encoding="utf-8") as f:
        f.write("// Erzeugt von tools/make_matrix_glyphs.py – nicht von Hand ändern.\n")
        f.write("// Schrift: Noto Sans JP (SIL Open Font License 1.1)\n#pragma once\n#include <stdint.h>\n\n")
        f.write(f"#define MX_CW {CW}\n#define MX_CH {CH}\n")
        f.write(f"#define MX_RAIN_GLYPHS {rain_count}   // 0..{rain_count - 1}: Katakana (gespiegelt), Ziffern, Zeichen\n")
        f.write(f"#define MX_GLYPHS {len(chars)}\n\n")
        f.write("// 4 Bit je Pixel, zwei Pixel je Byte, zeilenweise\n")
        f.write(f"static const uint8_t MX_GLYPH[MX_GLYPHS][{CW * CH // 2}] = {{\n")
        for packed in data:
            f.write("  {" + ",".join(str(b) for b in packed) + "},\n")
        f.write("};\n\n// Zeichen für den Text (txt): Unicode -> Index\n")
        f.write("static const struct { uint16_t cp; uint8_t idx; } MX_TEXTMAP[] = {\n")
        for i, (ch, _, _) in enumerate(chars):
            if i >= len(KATAKANA):
                f.write(f"  {{0x{ord(ch):04x}, {i}}},\n")
        f.write("};\n")
    # Vorschau
    sheet = Image.new("L", (CW * 20, CH * ((len(chars) + 19) // 20)), 0)
    for i, (ch, m, box) in enumerate(chars):
        sheet.paste(render(fp, ch, m, box), ((i % 20) * CW, (i // 20) * CH))
    sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save("/tmp/mx_glyphs.png")
    print(f"{len(chars)} Zeichen, davon {rain_count} für den Regen")

main()
