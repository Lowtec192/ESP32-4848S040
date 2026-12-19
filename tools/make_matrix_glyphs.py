#!/usr/bin/env python3
"""Zeichen für den Matrix-Regen als 4-Bit-Alphabitmaps -> Wandpanel/MatrixGlyphs.h

Drei Größen (16 x 20, 12 x 15, 10 x 12): Halbbreiten-Katakana wie im Film gespiegelt,
dazu Ziffern und Zeichen für den Text (txt). Außerdem große, fette Ziffern für den
Bildschirmschoner „Uhr aus Matrix-Zeichen“ (Form der Uhrzeit).

Schriften (SIL OFL 1.1), Dateien als Argumente, z. B.
  curl -L -o NotoSansJP.ttf "https://raw.githubusercontent.com/google/fonts/main/ofl/notosansjp/NotoSansJP%5Bwght%5D.ttf"
  curl -L -o SourceSans3.ttf "https://raw.githubusercontent.com/google/fonts/main/ofl/sourcesans3/SourceSans3%5Bwght%5D.ttf"
  python3 tools/make_matrix_glyphs.py NotoSansJP.ttf SourceSans3.ttf
"""
import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageOps

SIZES = [  # Zellgröße, Zeichen darin
    (16, 20, 14, 18),
    (12, 15, 11, 14),
    (10, 12, 9, 11),
]
CLOCK_PX = 172         # Schriftgröße der Uhrzeit (Form)
CLOCK_WEIGHT = 800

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
    half = max(80 - x0, x1 - 80)   # waagerecht symmetrisch um die Mitte (x = 80)
    return (80 - half, y0, 80 + half, y1)

def render(font_path, ch, mirror, box, cw, ch_, bw, bh):
    img = big(font_path, ch).crop(box)
    if mirror:
        img = ImageOps.mirror(img)
    s = min(bw / img.width, bh / img.height)
    w, h = max(1, round(img.width * s)), max(1, round(img.height * s))
    img = img.resize((w, h), Image.LANCZOS)
    out = Image.new("L", (cw, ch_), 0)
    out.paste(img, ((cw - w) // 2, (ch_ - h) // 2))
    return out

def pack4(im):
    px = list(im.tobytes())
    if len(px) % 2:
        px.append(0)
    return [((px[i] >> 4) << 4) | (px[i + 1] >> 4) for i in range(0, len(px), 2)]

def clock_digits(font_path):
    """große Ziffern 0-9 und Doppelpunkt, gemeinsame Höhe, je eigene Breite"""
    font = ImageFont.truetype(font_path, CLOCK_PX)
    try:
        font.set_variation_by_axes([CLOCK_WEIGHT])
    except Exception:
        pass
    chars = "0123456789:"
    W = CLOCK_PX * 2
    imgs = []
    for c in chars:
        im = Image.new("L", (W, W), 0)
        ImageDraw.Draw(im).text((W // 4, int(W * 0.75)), c, fill=255, font=font, anchor="ls")
        imgs.append(im)
    y0 = min(im.getbbox()[1] for im in imgs)
    y1 = max(im.getbbox()[3] for im in imgs)
    out = []
    for c, im in zip(chars, imgs):
        adv = round(font.getlength(c))
        crop = im.crop((W // 4, y0, W // 4 + adv, y1))
        out.append((c, adv, crop))
    return out, y1 - y0

def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    fp, clockfp = sys.argv[1], sys.argv[2]
    kbox = group_box(fp, KATAKANA)
    lbox = group_box(fp, RAIN_EXTRA + TEXT)
    chars = [(c, True, kbox) for c in KATAKANA] + [(c, False, lbox) for c in RAIN_EXTRA + TEXT]
    rain_count = len(KATAKANA) + len(RAIN_EXTRA)
    root = os.path.join(os.path.dirname(__file__), "..", "Wandpanel")
    with open(os.path.join(root, "MatrixGlyphs.h"), "w", encoding="utf-8") as f:
        f.write("// Erzeugt von tools/make_matrix_glyphs.py – nicht von Hand ändern.\n")
        f.write("// Schriften: Noto Sans JP, Source Sans 3 (beide SIL Open Font License 1.1)\n#pragma once\n#include <stdint.h>\n\n")
        f.write(f"#define MX_RAIN_GLYPHS {rain_count}   // 0..{rain_count - 1}: Katakana (gespiegelt), Ziffern, Zeichen\n")
        f.write(f"#define MX_GLYPHS {len(chars)}\n\n")
        f.write("// 4 Bit je Pixel, zwei Pixel je Byte, zeilenweise\n")
        for cw, ch_, bw, bh in SIZES:
            f.write(f"inline const uint8_t MX_GLYPH_{cw}x{ch_}[MX_GLYPHS][{cw * ch_ // 2}] = {{\n")
            for c, mirror, box in chars:
                f.write("  {" + ",".join(str(b) for b in pack4(render(fp, c, mirror, box, cw, ch_, bw, bh))) + "},\n")
            f.write("};\n\n")
        f.write("// Zeichen für den Text (txt): Unicode -> Index\n")
        f.write("inline const struct { uint16_t cp; uint8_t idx; } MX_TEXTMAP[] = {\n")
        for i, (c, _, _) in enumerate(chars):
            if i >= len(KATAKANA):
                f.write(f"  {{0x{ord(c):04x}, {i}}},\n")
        f.write("};\n\n")
        # große Ziffern für die Form der Uhrzeit
        digits, h = clock_digits(clockfp)
        f.write(f"// Uhrzeit-Form: Source Sans 3, {CLOCK_PX} px, Gewicht {CLOCK_WEIGHT}; 4 Bit, zeilenweise, Zeilen auf volle Bytes aufgefüllt\n")
        f.write(f"#define MX_CLOCK_H {h}\n")
        for c, adv, im in digits:
            name = "colon" if c == ":" else c
            rows = []
            for y in range(h):
                rows += pack4(im.crop((0, y, adv, y + 1)))
            f.write(f"inline const uint8_t MX_CLK_{name}[] = {{" + ",".join(str(b) for b in rows) + "};\n")
        f.write("inline const struct { char c; uint8_t w; const uint8_t *bits; } MX_CLOCK[] = {\n")
        for c, adv, im in digits:
            name = "colon" if c == ":" else c
            f.write(f"  {{'{c}', {adv}, MX_CLK_{name}}},\n")
        f.write("};\n")
    # Vorschau
    sheets = []
    for cw, ch_, bw, bh in SIZES:
        sheet = Image.new("L", (cw * 20, ch_ * ((len(chars) + 19) // 20)), 0)
        for i, (c, m, box) in enumerate(chars):
            sheet.paste(render(fp, c, m, box, cw, ch_, bw, bh), ((i % 20) * cw, (i // 20) * ch_))
        sheets.append(sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST))
    total = Image.new("L", (max(s.width for s in sheets), sum(s.height + 20 for s in sheets)), 0)
    y = 0
    for s in sheets:
        total.paste(s, (0, y)); y += s.height + 20
    total.save("/tmp/mx_glyphs.png")
    print(f"{len(chars)} Zeichen, davon {rain_count} für den Regen; Uhrziffern {h} px hoch")

main()
